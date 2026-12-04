#ifndef WEBSEARCH_SEARCH_POSITIONAL_INCLUDE_PHRASE_SEARCH_HPP_
#define WEBSEARCH_SEARCH_POSITIONAL_INCLUDE_PHRASE_SEARCH_HPP_

#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

#include "posting_intersection.hpp"

namespace positional {

class PhraseSearch {
   public:
    // Span is last_position - first_position. Without a span all positions must be adjacent.
    std::vector<std::uint32_t> Run(const std::vector<skipping::PostingView>& words,
                                   std::optional<std::uint32_t> span = std::nullopt, bool use_jumps = true,
                                   skipping::Counters* counters = nullptr) const;

   private:
    struct Range {
        const std::vector<std::uint32_t>* positions;
        std::size_t begin;
        std::size_t end;
    };

    static bool Align(skipping::PostingView word, std::size_t& cursor, std::uint32_t document, bool use_jumps,
                      skipping::Counters* counters);
    static std::vector<Range> PositionRanges(const std::vector<skipping::PostingView>& words,
                                             const std::vector<std::size_t>& cursors);
    static bool Matches(const std::vector<Range>& ranges, std::optional<std::uint32_t> span,
                        skipping::Counters* counters);
};

}  // namespace positional
#endif  // WEBSEARCH_SEARCH_POSITIONAL_INCLUDE_PHRASE_SEARCH_HPP_
