#ifndef WEBSEARCH_SEARCH_INDEX_INCLUDE_INDEXER_HPP_
#define WEBSEARCH_SEARCH_INDEX_INCLUDE_INDEXER_HPP_

#include <cstdint>
#include <string>
#include <vector>

#include "corpus_reader.hpp"
#include "index.hpp"
#include "tokenizer.hpp"

namespace indexing {
// Builds an index from escaped TSV records: title, URL, text.
class Indexer {
   public:
    Indexer() = default;
    Indexer(const Indexer&) = default;
    Indexer& operator=(const Indexer&) = default;

    // Throws std::runtime_error for invalid records or input failures.
    Index Build(const std::string& corpus_path) const;

   private:
    using SourceDocument = CorpusDocument;

    struct Occurrence {
        std::string term;
        DocId doc = 0;
        std::uint32_t count = 1;
        // Local token position before grouping; offset into Corpus::positions afterwards.
        std::uint64_t position_begin = 0;
    };

    struct Corpus {
        std::vector<Document> documents;
        std::vector<Occurrence> occurrences;
        std::vector<std::uint32_t> positions;
        Statistics statistics;
        std::vector<std::uint64_t> frequencies;
    };

    Corpus ReadCorpus(const std::string& path) const;
    void AddDocument(SourceDocument document, Corpus& corpus) const;
    std::vector<Occurrence> CollectTerms(const SourceDocument& document, DocId id, Statistics& statistics) const;
    std::vector<Term> BuildTerms(Corpus& corpus) const;

    static bool Before(const Occurrence& a, const Occurrence& b);
    static void MergeSort(std::vector<Occurrence>& values);

    Tokenizer tokenizer_;
};
}  // namespace indexing

#endif  // WEBSEARCH_SEARCH_INDEX_INCLUDE_INDEXER_HPP_
