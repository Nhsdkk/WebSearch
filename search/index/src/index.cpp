#include "index.hpp"

#include <cstddef>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "checked_arithmetic.hpp"

namespace indexing {
double IndexingTimings::TotalSeconds() const {
    return (static_cast<double>(build_nanoseconds) + static_cast<double>(write_nanoseconds)) / 1e9;
}

double IndexingTimings::MillisecondsPerDocument(std::uint64_t documents) const {
    return documents == 0 ? 0.0 : TotalSeconds() * 1000.0 / static_cast<double>(documents);
}

double IndexingTimings::MillisecondsPerKib(std::uint64_t text_bytes) const {
    return text_bytes == 0 ? 0.0 : TotalSeconds() * 1000.0 / (static_cast<double>(text_bytes) / 1024.0);
}

double IndexingTimings::DocumentsPerSecond(std::uint64_t documents) const {
    const auto seconds = TotalSeconds();
    return seconds == 0 ? 0.0 : static_cast<double>(documents) / seconds;
}

double IndexingTimings::KibPerSecond(std::uint64_t text_bytes) const {
    const auto seconds = TotalSeconds();
    return seconds == 0 ? 0.0 : static_cast<double>(text_bytes) / 1024.0 / seconds;
}

Index::Index(std::vector<Document> documents, std::vector<Term> terms, const Statistics& statistics,
             std::optional<std::vector<std::uint64_t>> frequencies, bool has_coordinates, compression::Encoding encoding,
             std::optional<skipping::SkipDirectory> skips)
    : documents_(std::move(documents)),
      terms_(std::move(terms)),
      statistics_(statistics),
      frequencies_(std::move(frequencies)),
      has_coordinates_(has_coordinates),
      encoding_(encoding),
      skips_(std::move(skips)) {
    statistics_.posting_count = 0;
    std::uint64_t positions = 0;
    for (const auto& term : terms_) {
        statistics_.posting_count = detail::CheckedArithmetic::Add(statistics_.posting_count, term.postings.size());
        positions = detail::CheckedArithmetic::Add(positions, term.coordinates.positions.size());
    }
    statistics_.position_count = has_coordinates_ ? std::optional<std::uint64_t>(positions) : std::nullopt;
}

double Statistics::AveragePositionsPerTerm(std::size_t terms) const {
    return !position_count || terms == 0 ? 0 : static_cast<double>(*position_count) / terms;
}

double Statistics::AveragePositionsPerPosting() const {
    return !position_count || posting_count == 0 ? 0 : static_cast<double>(*position_count) / posting_count;
}

const DocList& Index::Lookup(const std::string& term) const {
    const auto* found = Find(term);
    return found ? found->postings : empty_postings_;
}

const Term* Index::Find(const std::string& term) const {
    std::size_t left = 0;
    std::size_t right = terms_.size();

    while (left < right) {
        const std::size_t middle = left + (right - left) / 2;
        if (terms_[middle].text < term) {
            left = middle + 1;
        } else {
            right = middle;
        }
    }
    return left < terms_.size() && terms_[left].text == term ? &terms_[left] : nullptr;
}

void Index::ValidateCoordinates() const {
    if (!has_coordinates_) {
        return;
    }
    if (!frequencies_ || frequencies_->size() != terms_.size()) {
        throw std::runtime_error("Positional indexes require collection frequencies");
    }

    std::uint64_t total = 0;
    for (std::size_t i = 0; i < terms_.size(); ++i) {
        const auto& term = terms_[i];
        if (term.coordinates.frequencies.size() != term.postings.size() ||
            term.coordinates.positions.size() != frequencies_->at(i) ||
            term.coordinates.positions.size() > statistics_.token_count - total) {
            throw std::runtime_error("Coordinate counters do not match index statistics");
        }
        std::size_t cursor = 0;
        for (std::size_t posting = 0; posting < term.postings.size(); ++posting) {
            const auto doc = term.postings[posting];
            const auto frequency = term.coordinates.frequencies[posting];
            if (doc >= documents_.size() || (posting != 0 && doc <= term.postings[posting - 1])) {
                throw std::runtime_error("Coordinate document ID out of range");
            }
            if (frequency == 0 || frequency > term.coordinates.positions.size() - cursor) {
                throw std::runtime_error("Invalid per-document term frequency");
            }
            for (std::uint32_t position = 0; position < frequency; ++position) {
                const auto value = term.coordinates.positions[cursor];
                if (value >= statistics_.token_count || value == UINT32_MAX ||
                    (position != 0 && value <= term.coordinates.positions[cursor - 1])) {
                    throw std::runtime_error("Invalid or non-increasing token position");
                }
                ++cursor;
            }
        }
        if (cursor != term.coordinates.positions.size()) {
            throw std::runtime_error("Unreferenced coordinates");
        }
        total += term.coordinates.positions.size();
    }
    if (total != statistics_.token_count) {
        throw std::runtime_error("Coordinate total does not match token count");
    }
}
}  // namespace indexing
