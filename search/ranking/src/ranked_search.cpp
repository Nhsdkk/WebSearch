#include "ranked_search.hpp"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "manual_merge_sort.hpp"

namespace ranking {

RankedSearch::RankedSearch(const indexing::Index& index, const boolsearch::BooleanSearch& boolean)
    : index_(index), boolean_(boolean) {
    if (!available()) {
        return;
    }
    index_.ValidateCoordinates();

    exact_norms_.resize(index.documents().size());
    stem_norms_.resize(index.documents().size());
    lemma_norms_.resize(index.documents().size());
    for (const auto& term : index.terms()) {
        AccumulateNorms(term.postings, term.coordinates.frequencies, exact_norms_);
    }
    for (const auto& stem : boolean.stems().entries()) {
        AccumulateNorms(stem.postings, stem.frequencies, stem_norms_);
    }
    for (const auto& lemma : boolean.lemmas().entries()) {
        AccumulateNorms(lemma.postings, lemma.frequencies, lemma_norms_);
    }
    for (auto* norms : {&exact_norms_, &stem_norms_, &lemma_norms_}) {
        for (auto& norm : *norms) {
            norm = std::sqrt(norm);
        }
    }
}

SearchResult RankedSearch::Search(const std::string& query, boolsearch::MatchMode mode,
                                  boolsearch::SearchOptions options) const {
    const bool allow_partial = available() && !options.force_boolean;
    const auto evaluated = boolean_.Evaluate(query, mode, allow_partial, options);
    SearchResult result;
    result.ranked = available();
    result.strict = !allow_partial || evaluated.explicit_boolean;
    if (!available()) {
        for (const auto id : evaluated.documents) {
            result.hits.push_back({id, 0});
        }
        return result;
    }

    const auto terms = CollectTerms(evaluated.positive_terms, mode);
    std::vector<double> scores(index_.documents().size());
    const auto query_norm = AccumulateScores(terms, mode, scores);
    const auto& norms = mode == boolsearch::MatchMode::kExact   ? exact_norms_
                        : mode == boolsearch::MatchMode::kLemma ? lemma_norms_
                                                                : stem_norms_;
    for (const auto id : evaluated.documents) {
        const auto denominator = query_norm * norms[id];
        result.hits.push_back({id, denominator == 0 ? 0 : scores[id] / denominator});
    }
    search_common::ManualMergeSort::Sort(result.hits);
    return result;
}

double RankedSearch::Weight(std::uint32_t tf, std::size_t df, std::size_t documents) {
    if (df == 0 || df > documents) {
        throw std::invalid_argument("TF-IDF requires a valid document frequency");
    }
    return tf == 0 ? 0 : (1 + std::log(static_cast<double>(tf))) * (1 + std::log((documents + 1.0) / (df + 1.0)));
}

RankedSearch::PostingView RankedSearch::Lookup(const std::string& term, boolsearch::MatchMode mode) const {
    if (mode != boolsearch::MatchMode::kExact) {
        const auto* found = boolean_.forms(mode).Find(term);
        return found ? PostingView{&found->postings, &found->frequencies} : PostingView{};
    }
    const auto* found = index_.Find(term);
    return found ? PostingView{&found->postings, &found->coordinates.frequencies} : PostingView{};
}

std::vector<RankedSearch::QueryTerm> RankedSearch::CollectTerms(const std::vector<std::string>& words,
                                                                boolsearch::MatchMode mode) const {
    std::vector<QueryTerm> occurrences;
    for (const auto& word : words) {
        occurrences.push_back({mode == boolsearch::MatchMode::kExact ? word : boolean_.forms(mode).Normalize(word)});
    }
    search_common::ManualMergeSort::Sort(occurrences);

    std::vector<QueryTerm> terms;
    for (auto& occurrence : occurrences) {
        if (!terms.empty() && terms.back().text == occurrence.text) {
            ++terms.back().count;
        } else {
            terms.push_back(std::move(occurrence));
        }
    }
    return terms;
}

double RankedSearch::AccumulateScores(const std::vector<QueryTerm>& terms, boolsearch::MatchMode mode,
                                      std::vector<double>& scores) const {
    double query_squared_norm = 0;
    for (const auto& term : terms) {
        const auto posting = Lookup(term.text, mode);
        if (!posting.documents) {
            continue;
        }

        const auto df = posting.documents->size();
        const auto query_weight = Weight(term.count, df, index_.documents().size());
        query_squared_norm += query_weight * query_weight;
        for (std::size_t i = 0; i < df; ++i) {
            const auto document_weight = Weight(posting.frequencies->at(i), df, index_.documents().size());
            scores[posting.documents->at(i)] += query_weight * document_weight;
        }
    }
    return std::sqrt(query_squared_norm);
}

void RankedSearch::AccumulateNorms(const indexing::DocList& documents, const std::vector<std::uint32_t>& frequencies,
                                   std::vector<double>& norms) const {
    for (std::size_t i = 0; i < documents.size(); ++i) {
        const auto weight = Weight(frequencies.at(i), documents.size(), index_.documents().size());
        norms[documents[i]] += weight * weight;
    }
}

}  // namespace ranking
