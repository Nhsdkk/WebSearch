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

StemIndex::Entry StemIndex::Merge(const indexing::Index& index, const std::vector<Source>& sources, std::size_t begin,
                                  std::size_t end) {
    if (end - begin == 1) {
        const auto& term = index.terms()[sources[begin].term];
        return {{}, term.postings, term.coordinates.frequencies};
    }

    const auto middle = begin + (end - begin) / 2;
    auto left = Merge(index, sources, begin, middle);
    auto right = Merge(index, sources, middle, end);

    Entry result;
    result.postings.reserve(left.postings.size() + right.postings.size());
    std::size_t i = 0;
    std::size_t j = 0;
    while (i < left.postings.size() || j < right.postings.size()) {
        if (j == right.postings.size() || (i < left.postings.size() && left.postings[i] < right.postings[j])) {
            result.postings.push_back(left.postings[i]);
            if (index.has_coordinates()) {
                result.frequencies.push_back(left.frequencies[i]);
            }
            ++i;
        } else if (i == left.postings.size() || right.postings[j] < left.postings[i]) {
            result.postings.push_back(right.postings[j]);
            if (index.has_coordinates()) {
                result.frequencies.push_back(right.frequencies[j]);
            }
            ++j;
        } else {
            result.postings.push_back(left.postings[i]);
            if (index.has_coordinates()) {
                const auto frequency = static_cast<std::uint64_t>(left.frequencies[i]) + right.frequencies[j];
                if (frequency > std::numeric_limits<std::uint32_t>::max()) {
                    throw std::runtime_error("Stem term frequency overflow");
                }
                result.frequencies.push_back(static_cast<std::uint32_t>(frequency));
            }
            ++i;
            ++j;
        }
    }
    return result;
}

}  // namespace boolsearch
