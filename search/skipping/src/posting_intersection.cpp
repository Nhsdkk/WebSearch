#include "posting_intersection.hpp"

#include <cstddef>
#include <cstdint>
#include <vector>

namespace skipping {

std::vector<std::uint32_t> PostingIntersection::Run(PostingView left, PostingView right, bool use_jumps,
                                                    Counters* counters) const {
    const auto& a = *left.documents;
    const auto& b = *right.documents;
    std::vector<std::uint32_t> result;
    result.reserve(a.size() < b.size() ? a.size() : b.size());
    // Dense, similarly sized lists benefit from the sequential merge. Checkpoints
    // pay off when one list must catch up to a substantially shorter list.
    const auto* left_skips =
        use_jumps && a.size() / kMinimumSizeRatio >= b.size() && left.skips && !left.skips->points().empty() ? left.skips
                                                                                                             : nullptr;
    const auto* right_skips =
        use_jumps && b.size() / kMinimumSizeRatio >= a.size() && right.skips && !right.skips->points().empty()
            ? right.skips
            : nullptr;

    std::size_t i = 0;
    std::size_t j = 0;
    while (i < a.size() && j < b.size()) {
        if (counters) {
            ++counters->document_comparisons;
        }
        if (a[i] < b[j]) {
            i = left_skips && b[j] - a[i] >= kMinimumDocumentGap ? left_skips->Advance(i, b[j], counters) : i + 1;
        } else if (b[j] < a[i]) {
            j = right_skips && a[i] - b[j] >= kMinimumDocumentGap ? right_skips->Advance(j, a[i], counters) : j + 1;
        } else {
            result.push_back(a[i]);
            ++i;
            ++j;
        }
    }
    return result;
}

}  // namespace skipping
