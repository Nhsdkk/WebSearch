#ifndef WEBSEARCH_SEARCH_RANKING_INCLUDE_RANKED_SEARCH_HPP_
#define WEBSEARCH_SEARCH_RANKING_INCLUDE_RANKED_SEARCH_HPP_

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "boolean_search/query.hpp"
#include "index.hpp"

namespace ranking {

struct Hit {
    indexing::DocId document = 0;
    double score = 0;

    static bool Before(const Hit& a, const Hit& b) {
        return a.score > b.score || (a.score == b.score && a.document < b.document);
    }
};

struct SearchResult {
    std::vector<Hit> hits;
    bool ranked = false;
    bool strict = true;
};

// Borrows both the immutable index and its Boolean engine. Norms are prepared once.
class RankedSearch {
   public:
    RankedSearch(const indexing::Index& index, const boolsearch::BooleanSearch& boolean);
    SearchResult Search(const std::string& query, boolsearch::MatchMode mode = boolsearch::MatchMode::kStem,
                        boolsearch::SearchOptions options = {}) const;
    bool available() const { return index_.has_coordinates(); }

    // Logarithmic TF and smoothed IDF; document and query vectors use the same weight.
    static double Weight(std::uint32_t tf, std::size_t df, std::size_t documents);

   private:
    struct QueryTerm {
        std::string text;
        std::uint32_t count = 1;
        static bool Before(const QueryTerm& a, const QueryTerm& b) { return a.text < b.text; }
    };

    struct PostingView {
        const indexing::DocList* documents = nullptr;
        const std::vector<std::uint32_t>* frequencies = nullptr;
    };

    PostingView Lookup(const std::string& term, boolsearch::MatchMode mode) const;
    std::vector<QueryTerm> CollectTerms(const std::vector<std::string>& words, boolsearch::MatchMode mode) const;
    double AccumulateScores(const std::vector<QueryTerm>& terms, boolsearch::MatchMode mode,
                            std::vector<double>& scores) const;
    void AccumulateNorms(const indexing::DocList& documents, const std::vector<std::uint32_t>& frequencies,
                         std::vector<double>& norms) const;

    const indexing::Index& index_;
    const boolsearch::BooleanSearch& boolean_;
    std::vector<double> exact_norms_;
    std::vector<double> stem_norms_;
    std::vector<double> lemma_norms_;
};

}  // namespace ranking
#endif  // WEBSEARCH_SEARCH_RANKING_INCLUDE_RANKED_SEARCH_HPP_
