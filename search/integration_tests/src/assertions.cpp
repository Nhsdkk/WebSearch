#include "assertions.hpp"

#include <gtest/gtest.h>

#include <cmath>
#include <filesystem>
#include <sstream>
#include <userver/crypto/hash.hpp>

namespace integration {

std::vector<userver::formats::json::Value> Assertions::JsonLines(const std::string& bytes) {
    std::vector<userver::formats::json::Value> result;
    std::istringstream input(bytes);
    std::string line;
    while (std::getline(input, line)) {
        EXPECT_FALSE(line.empty());
        result.push_back(userver::formats::json::FromString(line));
    }
    return result;
}

void Assertions::Search(const userver::formats::json::Value& response, const CorpusFixture& corpus,
                        const userver::formats::json::Value& query) {
    const auto expected = corpus.Expected(query);
    const auto frozen = query["ranked"];
    ASSERT_EQ(frozen.GetSize(), expected.size());
    for (std::size_t i = 0; i < expected.size(); ++i) {
        EXPECT_EQ(frozen[i]["id"].As<std::size_t>(), expected[i].id);
        EXPECT_NEAR(frozen[i]["score"].As<double>(), expected[i].score, 1e-12);
    }
    EXPECT_EQ(response["query"].As<std::string>(), query["query"].As<std::string>());
    EXPECT_EQ(response["mode"].As<std::string>(), query["mode"].As<std::string>());
    EXPECT_EQ(response["query_type"].As<std::string>(), query["strict"].As<bool>() ? "boolean" : "fuzzy");
    EXPECT_EQ(response["ranking"].As<std::string>(), "tf-idf");
    EXPECT_EQ(response["total"].As<std::size_t>(), expected.size());
    Time(response["elapsed_ms"]);
    const auto rows = response["results"];
    ASSERT_EQ(rows.GetSize(), expected.size());
    for (std::size_t i = 0; i < expected.size(); ++i) {
        const auto& hit = expected[i];
        const auto document = corpus.data()["documents"][hit.id];
        EXPECT_EQ(rows[i]["id"], frozen[i]["id"]);
        EXPECT_EQ(rows[i]["title"].As<std::string>(), document["title"].As<std::string>());
        EXPECT_EQ(rows[i]["url"].As<std::string>(), document["url"].As<std::string>());
        EXPECT_TRUE(std::isfinite(rows[i]["score"].As<double>()));
        EXPECT_NEAR(rows[i]["score"].As<double>(), frozen[i]["score"].As<double>(), 1e-9);
    }
}

void Assertions::SameResults(const userver::formats::json::Value& left, const userver::formats::json::Value& right) {
    EXPECT_EQ(left["total"].As<std::size_t>(), right["total"].As<std::size_t>());
    ASSERT_EQ(left["results"].GetSize(), right["results"].GetSize());
    for (std::size_t i = 0; i < left["results"].GetSize(); ++i) {
        for (const auto* key : {"id", "title", "url"}) {
            EXPECT_EQ(left["results"][i][key], right["results"][i][key]);
        }
        EXPECT_NEAR(left["results"][i]["score"].As<double>(), right["results"][i]["score"].As<double>(), 1e-9);
    }
}

void Assertions::Statistics(const userver::formats::json::Value& response, const CorpusFixture& corpus,
                            const std::filesystem::path& index) {
    const auto documents = corpus.data()["documents"].GetSize();
    const auto terms = corpus.Terms().size();
    const auto tokens = corpus.TokenCount();
    for (const auto* key : {"documents", "terms", "stem_terms", "tokens", "positions", "postings", "text_bytes"}) {
        EXPECT_EQ(response[key], corpus.data()["statistics"][key]);
    }
    EXPECT_EQ(response["documents"].As<std::size_t>(), documents);
    EXPECT_EQ(response["terms"].As<std::size_t>(), terms);
    EXPECT_EQ(response["stem_terms"].As<std::size_t>(), corpus.Terms("stem").size());
    EXPECT_EQ(response["tokens"].As<std::size_t>(), tokens);
    EXPECT_EQ(response["positions"].As<std::size_t>(), tokens);
    EXPECT_EQ(response["postings"].As<std::size_t>(), corpus.PostingCount());
    EXPECT_EQ(response["text_bytes"].As<std::size_t>(), corpus.TextBytes());
    EXPECT_EQ(response["index_bytes"].As<std::size_t>(), std::filesystem::file_size(index));
    EXPECT_EQ(response["index_sha256"].As<std::string>(), userver::crypto::hash::Sha256(Workspace::ReadFile(index)));
    EXPECT_NEAR(response["average_term_characters"].As<double>(), corpus.TermCharacters() / static_cast<double>(terms),
                1e-9);
    EXPECT_NEAR(response["average_token_characters"].As<double>(),
                corpus.TokenCharacters() / static_cast<double>(tokens), 1e-9);
    EXPECT_NEAR(response["average_positions_per_term"].As<double>(), tokens / static_cast<double>(terms), 1e-9);
    EXPECT_NEAR(response["average_positions_per_posting"].As<double>(),
                tokens / static_cast<double>(corpus.PostingCount()), 1e-9);
    Time(response["load_ms"]);
    Time(response["build_ms"]);
    Time(response["write_ms"]);
    const auto seconds = response["total_seconds"].As<double>();
    EXPECT_NEAR(seconds * 1000, response["build_ms"].As<double>() + response["write_ms"].As<double>(), 1e-7);
    EXPECT_NEAR(response["ms_per_document"].As<double>(), seconds * 1000 / documents, 1e-7);
    EXPECT_NEAR(response["ms_per_kib"].As<double>(), seconds * 1000 / (corpus.TextBytes() / 1024.0), 1e-7);
    EXPECT_NEAR(response["documents_per_second"].As<double>(), documents / seconds, 1e-7);
    EXPECT_NEAR(response["kib_per_second"].As<double>(), corpus.TextBytes() / 1024.0 / seconds, 1e-7);
}

void Assertions::Time(const userver::formats::json::Value& value) {
    const auto number = value.As<double>();
    EXPECT_TRUE(std::isfinite(number));
    EXPECT_GE(number, 0);
}

}  // namespace integration
