#include "boolean_search/jump_catalog.hpp"

#include <cstddef>
#include <cstdint>

namespace boolsearch {

JumpCatalog::JumpCatalog(const indexing::Index& index, const StemIndex& stems, std::uint32_t stride,
                         const WordFormIndex* lemmas)
    : index_(index),
      stride_(stride == 0 ? (index.skips() ? index.skips()->stride : skipping::SkipTable::kDefaultStride) : stride) {
    borrowed_ = index.skips() && index.skips()->stride == stride_;
    if (!borrowed_) {
        terms_.reserve(index.terms().size());
        for (const auto& term : index.terms()) {
            terms_.emplace_back(term.postings, term.coordinates.frequencies, stride_);
        }
    }
    if (lemmas) {
        lemmas_.reserve(lemmas->size());
        for (const auto& lemma : lemmas->entries()) {
            lemmas_.emplace_back(lemma.postings, lemma.frequencies, stride_);
        }
    }
    stems_.reserve(stems.size());
    for (const auto& stem : stems.entries()) {
        stems_.emplace_back(stem.postings, stem.frequencies, stride_);
    }
}

const skipping::SkipTable& JumpCatalog::Term(std::size_t index) const {
    return borrowed_ ? index_.skips()->terms.at(index) : terms_.at(index);
}

std::uint64_t JumpCatalog::OriginalPointCount() const {
    std::uint64_t count = 0;
    for (std::size_t i = 0; i < index_.terms().size(); ++i) {
        count += Term(i).points().size();
    }
    return count;
}

}  // namespace boolsearch
