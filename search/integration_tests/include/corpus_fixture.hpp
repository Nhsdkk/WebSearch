#ifndef SEARCH_INTEGRATION_TESTS_INCLUDE_CORPUS_FIXTURE_HPP_
#define SEARCH_INTEGRATION_TESTS_INCLUDE_CORPUS_FIXTURE_HPP_

#include <cstddef>
#include <filesystem>
#include <string>
#include <userver/formats/json.hpp>
#include <vector>

#include "process_runner.hpp"
#include "workspace.hpp"

namespace integration {

struct ExpectedHit {
    std::size_t id = 0;
    double score = 0;
};

struct TermCount {
    std::string text;
    std::size_t frequency = 0;
    std::size_t documents = 0;
};

// Goldens contain manually specified tokens and query membership, never product search output.
class CorpusFixture {
   public:
    explicit CorpusFixture(const std::string& name = "main");
    std::filesystem::path CopyTo(Workspace& workspace, const std::string& name = "corpus.tsv") const;
    std::filesystem::path Build(Workspace& workspace, const std::string& name = "index.bin",
                                const std::string& encoding = "vbyte", unsigned stride = 24) const;
    static std::filesystem::path Pagination(Workspace& workspace, std::size_t documents);

    const userver::formats::json::Value& data() const { return data_; }
    std::vector<std::string> Tokens(std::size_t document, const std::string& mode) const;
    std::vector<TermCount> Terms(const std::string& mode = "exact") const;
    std::vector<ExpectedHit> Expected(const userver::formats::json::Value& query) const;
    std::size_t TokenCount() const;
    std::size_t PostingCount() const;
    std::size_t TextBytes() const;
    std::size_t TokenCharacters() const;
    std::size_t TermCharacters() const;
    static std::size_t Characters(const std::string& text);

   private:
    std::string Stem(const std::string& token) const;
    userver::formats::json::Value data_;
    std::string tsv_;
};

}  // namespace integration
#endif  // SEARCH_INTEGRATION_TESTS_INCLUDE_CORPUS_FIXTURE_HPP_
