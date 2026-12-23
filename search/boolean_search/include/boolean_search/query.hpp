#ifndef WEBSEARCH_SEARCH_BOOLEAN_SEARCH_INCLUDE_BOOLEAN_SEARCH_QUERY_HPP_
#define WEBSEARCH_SEARCH_BOOLEAN_SEARCH_INCLUDE_BOOLEAN_SEARCH_QUERY_HPP_

#include <cstddef>
#include <string>
#include <vector>

#include "boolean_search/jump_catalog.hpp"
#include "boolean_search/match_mode.hpp"
#include "boolean_search/stem_index.hpp"
#include "index.hpp"

namespace boolsearch {
// Searches a borrowed index, which must stay alive and unchanged.
// Concurrent calls use separate parsers and result lists.
class BooleanSearch {
   public:
    struct Evaluation {
        indexing::DocList documents;
        std::vector<std::string> positive_terms;
        bool explicit_boolean = false;
    };

    explicit BooleanSearch(const indexing::Index& index);
    BooleanSearch(indexing::Index&&) = delete;
    BooleanSearch(const indexing::Index&&) = delete;

    // Copies and moves preserve the index reference.
    BooleanSearch(const BooleanSearch&) = default;
    BooleanSearch& operator=(const BooleanSearch&) = delete;
    BooleanSearch(BooleanSearch&&) noexcept = default;
    BooleanSearch& operator=(BooleanSearch&&) = delete;

    // Returns matching IDs in ascending order. An empty query has no matches.
    // Throws std::runtime_error for invalid syntax, UTF-8, or query limits.
    indexing::DocList Search(const std::string& query, MatchMode mode = MatchMode::kStem,
                             SearchOptions options = {}) const;
    Evaluation Evaluate(const std::string& query, MatchMode mode, bool allow_partial, SearchOptions options = {}) const;
    const StemIndex& stems() const { return stems_; }
    std::size_t stem_count() const { return stems_.size(); }
    const WordFormIndex& lemmas() const { return lemmas_; }
    std::size_t lemma_count() const { return lemmas_.size(); }
    const WordFormIndex& forms(MatchMode mode) const { return mode == MatchMode::kLemma ? lemmas_ : stems_; }
    const JumpCatalog& jumps() const { return jumps_; }

   private:
    class Parser;

    static indexing::DocList Unite(const indexing::DocList& a, const indexing::DocList& b);
    static indexing::DocList Complement(const indexing::DocList& values, std::size_t document_count);

    const indexing::Index& index_;
    StemIndex stems_;
    WordFormIndex lemmas_;
    JumpCatalog jumps_;
};
}  // namespace boolsearch

#endif  // WEBSEARCH_SEARCH_BOOLEAN_SEARCH_INCLUDE_BOOLEAN_SEARCH_QUERY_HPP_
