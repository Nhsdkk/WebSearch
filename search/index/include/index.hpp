#ifndef WEBSEARCH_SEARCH_INDEX_INCLUDE_INDEX_HPP_
#define WEBSEARCH_SEARCH_INDEX_INCLUDE_INDEX_HPP_

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "posting_codec.hpp"
#include "skip_table.hpp"

namespace indexing {
// In-memory document metadata, sorted terms and posting lists. Tokenization,
// index construction and binary storage are provided by separate classes.
using DocId = std::uint32_t;
using DocList = std::vector<DocId>;

struct Document {
    std::string title;
    std::string url;
};

struct Term {
    std::string text;
    DocList postings;
    compression::Coordinates coordinates;
};

struct IndexingTimings {
    std::uint64_t build_nanoseconds = 0;
    std::uint64_t write_nanoseconds = 0;

    double TotalSeconds() const;
    double MillisecondsPerDocument(std::uint64_t documents) const;
    double MillisecondsPerKib(std::uint64_t text_bytes) const;
    double DocumentsPerSecond(std::uint64_t documents) const;
    double KibPerSecond(std::uint64_t text_bytes) const;
};

struct Statistics {
    std::uint64_t text_bytes = 0;
    std::uint64_t token_count = 0;
    std::uint64_t token_characters = 0;
    std::uint64_t term_characters = 0;
    std::optional<IndexingTimings> indexing;
    std::uint64_t posting_count = 0;
    std::optional<std::uint64_t> position_count;

    double AveragePositionsPerTerm(std::size_t terms) const;
    double AveragePositionsPerPosting() const;
};

// Owns sorted, unique terms and postings; document IDs index documents().
// Concurrent reads require the index to stay alive and unchanged.
class Index {
   public:
    Index() = default;
    Index(std::vector<Document> documents, std::vector<Term> terms, const Statistics& statistics,
          std::optional<std::vector<std::uint64_t>> frequencies = std::nullopt, bool has_coordinates = false,
          compression::Encoding encoding = compression::Encoding::kVariableByte,
          std::optional<skipping::SkipDirectory> skips = std::nullopt);

    Index(const Index&) = default;
    Index& operator=(const Index&) = default;
    Index(Index&&) noexcept = default;
    Index& operator=(Index&&) noexcept = default;

    const std::vector<Document>& documents() const { return documents_; }
    const std::vector<Term>& terms() const { return terms_; }
    const Statistics& statistics() const { return statistics_; }
    const std::optional<std::vector<std::uint64_t>>& frequencies() const { return frequencies_; }
    bool has_coordinates() const { return has_coordinates_; }
    compression::Encoding encoding() const { return encoding_; }
    const std::optional<skipping::SkipDirectory>& skips() const { return skips_; }
    void ValidateCoordinates() const;
    const Term* Find(const std::string& term) const;

    // Returns postings for a normalized term, or an empty list if it is absent.
    // The reference remains valid until the index is replaced or destroyed.
    const DocList& Lookup(const std::string& term) const;

   private:
    std::vector<Document> documents_;
    std::vector<Term> terms_;
    Statistics statistics_;
    std::optional<std::vector<std::uint64_t>> frequencies_;
    bool has_coordinates_ = false;
    compression::Encoding encoding_ = compression::Encoding::kVariableByte;
    std::optional<skipping::SkipDirectory> skips_;
    DocList empty_postings_;
};
}  // namespace indexing

#endif  // WEBSEARCH_SEARCH_INDEX_INCLUDE_INDEX_HPP_
