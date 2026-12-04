#include "phrase_search.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <stdexcept>
#include <vector>

namespace positional {

std::vector<std::uint32_t> PhraseSearch::Run(const std::vector<skipping::PostingView>& words,
                                             std::optional<std::uint32_t> span, bool use_jumps,
                                             skipping::Counters* counters) const {
    if (words.empty() || (span && *span < words.size() - 1)) {
        return {};
    }
    std::size_t driver = 0;
    for (std::size_t i = 0; i < words.size(); ++i) {
        if (!words[i].documents || words[i].documents->empty()) {
            return {};
        }
        if (words[i].documents->size() < words[driver].documents->size()) {
            driver = i;
        }
    }

    std::vector<std::uint32_t> result;
    std::vector<std::size_t> cursors(words.size());
    for (; cursors[driver] < words[driver].documents->size(); ++cursors[driver]) {
        const auto document = words[driver].documents->at(cursors[driver]);
        bool candidate = true;
        for (std::size_t i = 0; i < words.size(); ++i) {
            if (i != driver && !Align(words[i], cursors[i], document, use_jumps, counters)) {
                if (cursors[i] == words[i].documents->size()) {
                    return result;
                }
                candidate = false;
                break;
            }
        }
        if (candidate && Matches(PositionRanges(words, cursors), span, counters)) {
            result.push_back(document);
        }
    }
    return result;
}

bool PhraseSearch::Align(skipping::PostingView word, std::size_t& cursor, std::uint32_t document, bool use_jumps,
                         skipping::Counters* counters) {
    const auto& documents = *word.documents;
    const auto* table = use_jumps && word.skips && !word.skips->points().empty() ? word.skips : nullptr;
    while (cursor < documents.size()) {
        if (counters) {
            ++counters->document_comparisons;
        }
        if (documents[cursor] >= document) {
            return documents[cursor] == document;
        }
        cursor = table ? table->Advance(cursor, document, counters) : cursor + 1;
    }
    return false;
}

std::vector<PhraseSearch::Range> PhraseSearch::PositionRanges(const std::vector<skipping::PostingView>& words,
                                                              const std::vector<std::size_t>& cursors) {
    std::vector<Range> ranges;
    for (std::size_t i = 0; i < words.size(); ++i) {
        const auto& word = words[i];
        if (!word.frequencies || !word.positions || !word.skips) {
            throw std::runtime_error("Phrase search requires positional postings");
        }
        const auto begin = word.skips->PositionOffset(*word.frequencies, cursors[i]);
        const auto count = word.frequencies->at(cursors[i]);
        if (begin > word.positions->size() || count > word.positions->size() - begin) {
            throw std::runtime_error("Invalid phrase position range");
        }
        ranges.push_back({word.positions, static_cast<std::size_t>(begin), static_cast<std::size_t>(begin + count)});
    }
    return ranges;
}

bool PhraseSearch::Matches(const std::vector<Range>& ranges, std::optional<std::uint32_t> span,
                           skipping::Counters* counters) {
    std::vector<std::size_t> cursors;
    for (const auto& range : ranges) {
        cursors.push_back(range.begin);
    }

    for (auto first = ranges[0].begin; first < ranges[0].end; ++first) {
        const auto start = ranges[0].positions->at(first);
        auto previous = start;
        bool matched = true;
        for (std::size_t i = 1; i < ranges.size(); ++i) {
            const auto& range = ranges[i];
            while (cursors[i] < range.end && range.positions->at(cursors[i]) <= previous) {
                if (counters) {
                    ++counters->position_comparisons;
                }
                ++cursors[i];
            }
            if (cursors[i] == range.end) {
                return false;
            }
            const auto position = range.positions->at(cursors[i]);
            if (counters) {
                ++counters->position_comparisons;
            }
            if ((!span && position != static_cast<std::uint64_t>(previous) + 1) || (span && position - start > *span)) {
                matched = false;
                break;
            }
            previous = position;
        }
        if (matched) {
            return true;
        }
    }
    return false;
}

}  // namespace positional
