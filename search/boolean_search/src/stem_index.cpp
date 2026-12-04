#include "boolean_search/stem_index.hpp"

#include <cstddef>
#include <limits>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "index.hpp"
#include "manual_merge_sort.hpp"

namespace boolsearch {

StemIndex::StemIndex(const indexing::Index& index) {
    std::vector<Source> sources;
    sources.reserve(index.terms().size());
    for (std::size_t i = 0; i < index.terms().size(); ++i) {
        sources.push_back({stemmer_.Stem(index.terms()[i].text), i});
    }

    search_common::ManualMergeSort::Sort(sources);
    for (std::size_t begin = 0; begin < sources.size();) {
        auto end = begin + 1;
        while (end < sources.size() && sources[end].stem == sources[begin].stem) {
            ++end;
        }

        auto entry = Merge(index, sources, begin, end);
        entry.stem = std::move(sources[begin].stem);
        entries_.push_back(std::move(entry));
        begin = end;
    }
}

const indexing::DocList& StemIndex::Lookup(const std::string& normalized_token) const {
    const auto stem = stemmer_.Stem(normalized_token);
    const auto* found = FindStem(stem);
    return found ? found->postings : empty_;
}

const StemIndex::Entry* StemIndex::FindStem(const std::string& stem) const {
    std::size_t left = 0;
    auto right = entries_.size();
    while (left < right) {
        const auto middle = left + (right - left) / 2;
        if (entries_[middle].stem < stem) {
            left = middle + 1;
        } else {
            right = middle;
        }
    }

    return left < entries_.size() && entries_[left].stem == stem ? &entries_[left] : nullptr;
}

void StemIndex::Entry::Append(const Entry& source, std::size_t posting, std::size_t& position, bool coordinates) {
    postings.push_back(source.postings[posting]);
    if (!coordinates) {
        return;
    }
    const auto count = source.frequencies[posting];
    frequencies.push_back(count);
    positions.insert(positions.end(), source.positions.begin() + position, source.positions.begin() + position + count);
    position += count;
}

void StemIndex::Entry::AppendMerged(const Entry& left, const Entry& right, std::size_t i, std::size_t j,
                                    std::size_t& left_position, std::size_t& right_position, bool coordinates) {
    postings.push_back(left.postings[i]);
    if (!coordinates) {
        return;
    }
    const auto frequency = static_cast<std::uint64_t>(left.frequencies[i]) + right.frequencies[j];
    if (frequency > std::numeric_limits<std::uint32_t>::max()) {
        throw std::runtime_error("Stem term frequency overflow");
    }
    frequencies.push_back(static_cast<std::uint32_t>(frequency));

    const auto left_end = left_position + left.frequencies[i];
    const auto right_end = right_position + right.frequencies[j];
    while (left_position < left_end || right_position < right_end) {
        if (right_position == right_end ||
            (left_position < left_end && left.positions[left_position] <= right.positions[right_position])) {
            positions.push_back(left.positions[left_position++]);
        } else {
            positions.push_back(right.positions[right_position++]);
        }
    }
}

StemIndex::Entry StemIndex::Merge(const indexing::Index& index, const std::vector<Source>& sources, std::size_t begin,
                                  std::size_t end) {
    if (end - begin == 1) {
        const auto& term = index.terms()[sources[begin].term];
        return {{}, term.postings, term.coordinates.frequencies, term.coordinates.positions};
    }

    const auto middle = begin + (end - begin) / 2;
    auto left = Merge(index, sources, begin, middle);
    auto right = Merge(index, sources, middle, end);

    Entry result;
    result.postings.reserve(left.postings.size() + right.postings.size());
    result.positions.reserve(left.positions.size() + right.positions.size());
    std::size_t i = 0;
    std::size_t j = 0;
    std::size_t left_position = 0;
    std::size_t right_position = 0;
    while (i < left.postings.size() || j < right.postings.size()) {
        if (j == right.postings.size() || (i < left.postings.size() && left.postings[i] < right.postings[j])) {
            result.Append(left, i++, left_position, index.has_coordinates());
        } else if (i == left.postings.size() || right.postings[j] < left.postings[i]) {
            result.Append(right, j++, right_position, index.has_coordinates());
        } else {
            result.AppendMerged(left, right, i++, j++, left_position, right_position, index.has_coordinates());
        }
    }
    return result;
}

}  // namespace boolsearch
