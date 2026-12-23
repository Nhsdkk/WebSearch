#ifndef WEBSEARCH_SEARCH_BOOLEAN_SEARCH_INCLUDE_BOOLEAN_SEARCH_JUMP_CATALOG_HPP_
#define WEBSEARCH_SEARCH_BOOLEAN_SEARCH_INCLUDE_BOOLEAN_SEARCH_JUMP_CATALOG_HPP_

#include <cstddef>
#include <cstdint>
#include <vector>

#include "boolean_search/stem_index.hpp"
#include "index.hpp"
#include "skip_table.hpp"

namespace boolsearch {

class JumpCatalog {
   public:
    JumpCatalog(const indexing::Index& index, const StemIndex& stems, std::uint32_t stride = 0,
                const WordFormIndex* lemmas = nullptr);
    const skipping::SkipTable& Term(std::size_t index) const;
    const skipping::SkipTable& Stem(std::size_t index) const { return stems_.at(index); }
    const skipping::SkipTable* Lemma(std::size_t index) const {
        return index < lemmas_.size() ? &lemmas_[index] : nullptr;
    }
    std::uint32_t stride() const { return stride_; }
    std::uint64_t OriginalPointCount() const;

   private:
    const indexing::Index& index_;
    std::uint32_t stride_;
    bool borrowed_ = false;
    std::vector<skipping::SkipTable> terms_;
    std::vector<skipping::SkipTable> stems_;
    std::vector<skipping::SkipTable> lemmas_;
};

struct SearchOptions {
    bool use_jumps = true;
    const JumpCatalog* catalog = nullptr;
    skipping::Counters* counters = nullptr;
    bool force_boolean = false;
};

}  // namespace boolsearch
#endif  // WEBSEARCH_SEARCH_BOOLEAN_SEARCH_INCLUDE_BOOLEAN_SEARCH_JUMP_CATALOG_HPP_
