#ifndef WEBSEARCH_SEARCH_SKIPPING_INCLUDE_POSTING_INTERSECTION_HPP_
#define WEBSEARCH_SEARCH_SKIPPING_INCLUDE_POSTING_INTERSECTION_HPP_

#include <cstdint>
#include <vector>

#include "skip_table.hpp"

namespace skipping {

struct PostingView {
    const std::vector<std::uint32_t>* documents = nullptr;
    const std::vector<std::uint32_t>* frequencies = nullptr;
    const std::vector<std::uint32_t>* positions = nullptr;
    const SkipTable* skips = nullptr;
};

class PostingIntersection {
   public:
    std::vector<std::uint32_t> Run(PostingView left, PostingView right, bool use_jumps = true,
                                   Counters* counters = nullptr) const;

   private:
    static constexpr std::uint32_t kMinimumSizeRatio = 4;
    static constexpr std::uint32_t kMinimumDocumentGap = 32;
};

}  // namespace skipping
#endif  // WEBSEARCH_SEARCH_SKIPPING_INCLUDE_POSTING_INTERSECTION_HPP_
