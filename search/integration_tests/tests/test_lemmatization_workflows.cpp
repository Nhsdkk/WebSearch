#include <cmath>
#include <filesystem>
#include <string>
#include <utility>
#include <vector>

#include "product_test.hpp"

namespace integration {

class LemmatizationWorkflowTest : public ProductTest {
   protected:
    void SetUp() override {
        ProductTest::SetUp();
        const auto source = std::filesystem::path(SEARCH_IT_FIXTURES) / "lemma.tsv";
        index_ = workspace_.Path("lemma.bin");
        const auto built = ProcessRunner::Execute(workspace_, "lemma-indexer",
                                                  {SEARCH_CLI_EXECUTABLE, "index", source.string(), index_.string()});
        ASSERT_EQ(built.exit_code, 0) << built.errors;
        ASSERT_EQ(service_.http().Upload(Workspace::ReadFile(index_), "lemma.bin").status, 200);
    }

    static std::vector<std::size_t> Ids(const json::Value& row) {
        std::vector<std::size_t> ids;
        for (const auto& hit : row["results"]) {
            ids.push_back(hit["id"].As<std::size_t>());
        }
        return ids;
    }
};

TEST_F(LemmatizationWorkflowTest, CliAndHttpMatchIndependentLemmaGoldensIncludingNegationAndPhrases) {
    struct Case {
        std::string query;
        std::vector<std::size_t> ids;
    };
    const std::vector<Case> cases{{"человеком", {2, 3}},
                                  {"идти", {0, 1, 2, 3}},
                                  {"«человек идти»", {2, 3}},
                                  {"!человек", {0, 1, 4, 5}},
                                  {"«идти человек»", {}},
                                  {"машина && !человек", {0, 1}},
                                  {"машина || человеком", {0, 1, 2, 3}}};
    for (const auto& sample : cases) {
        SCOPED_TRACE(sample.query);
        const auto cli = Cli(sample.query + "\n", {"--mode", "lemma"});
        ASSERT_EQ(cli.exit_code, 0) << cli.errors;
        const auto rows = Assertions::JsonLines(cli.output);
        ASSERT_EQ(rows.size(), 1);
        const auto response = service_.http().Search(sample.query, "1", "lemma");
        ASSERT_EQ(response.status, 200) << response.body;
        const auto http = response.Json();
        EXPECT_EQ(http["mode"].As<std::string>(), "lemma");
        EXPECT_EQ(Ids(rows[0]), sample.ids);
        EXPECT_EQ(Ids(http), sample.ids);
        Assertions::SameResults(rows[0], http);
        for (const auto& hit : http["results"]) {
            EXPECT_TRUE(std::isfinite(hit["score"].As<double>()));
        }
    }
    EXPECT_EQ(service_.http().Search("человеком", "1", "exact").Json()["total"].As<int>(), 0);
    EXPECT_EQ(service_.http().Search("человеком", "1", "stem").Json()["total"].As<int>(), 1);
    EXPECT_GT(service_.http().Request("/api/stats").Json()["lemma_terms"].As<int>(), 0);
}

TEST_F(LemmatizationWorkflowTest, LemmaSearchSurvivesFailedUploadAndUsesReplacementSnapshot) {
    EXPECT_EQ(service_.http().Search("человеком", "1", "lemma").Json()["total"].As<int>(), 2);
    EXPECT_EQ(service_.http().Upload("broken").status, 400);
    EXPECT_EQ(service_.http().Search("человеком", "1", "lemma").Json()["total"].As<int>(), 2);
    const auto replacement = corpus_.Build(workspace_, "replacement.bin");
    ASSERT_EQ(service_.http().Upload(Workspace::ReadFile(replacement)).status, 200);
    EXPECT_EQ(service_.http().Search("человеком", "1", "lemma").Json()["total"].As<int>(), 0);
    EXPECT_EQ(service_.http().Search("машинами", "1", "lemma").Json()["total"].As<int>(), 3);
}

TEST_F(LemmatizationWorkflowTest, QualityApiMeasuresLemmaAndRejectsMismatchedOrIncompleteJudgments) {
    json::ValueBuilder dataset(json::Type::kObject);
    dataset["index_sha256"] = userver::crypto::hash::Sha256(Workspace::ReadFile(index_));
    json::ValueBuilder sample(json::Type::kObject);
    sample["id"] = "people";
    sample["query"] = "человеком";
    sample["intent"] = "Люди независимо от словоформы";
    sample["category"] = "irregular";
    json::ValueBuilder judgments(json::Type::kArray);
    for (unsigned id : {2, 3}) {
        json::ValueBuilder row(json::Type::kObject);
        row["document_id"] = id;
        row["url"] = "https://lemma.test/" + std::to_string(id);
        row["relevant"] = true;
        row["reason"] = "Документ содержит слово человек или люди";
        judgments.PushBack(std::move(row));
    }
    sample["judgments"] = std::move(judgments);
    json::ValueBuilder queries(json::Type::kArray);
    queries.PushBack(sample.ExtractValue());
    dataset["queries"] = std::move(queries);
    const auto complete = dataset.ExtractValue();
    workspace_.Write("lemma-quality.json", json::ToString(complete));
    EXPECT_TRUE(service_.http().Request("/api/benchmark/quality?mode=lemma").Json()["available"].As<bool>());
    const auto measured = service_.http().Request("/api/benchmark/quality", R"({"mode":"lemma","repetitions":1})");
    ASSERT_EQ(measured.status, 200) << measured.body;
    EXPECT_DOUBLE_EQ(measured.Json()["macro"]["lemma_p_at20"].As<double>(), 0.1);
    EXPECT_DOUBLE_EQ(measured.Json()["macro"]["exact_p_at20"].As<double>(), 0);
    EXPECT_DOUBLE_EQ(measured.Json()["macro"]["lemma_pool_recall_at20"].As<double>(), 1);
    json::ValueBuilder wrong(complete);
    wrong["index_sha256"] = "wrong";
    workspace_.Write("lemma-quality.json", json::ToString(wrong.ExtractValue()));
    EXPECT_EQ(service_.http().Request("/api/benchmark/quality", R"({"mode":"lemma"})").status, 400);
    json::ValueBuilder wrong_dictionary(complete);
    wrong_dictionary["dictionary_fingerprint"] = "wrong";
    workspace_.Write("lemma-quality.json", json::ToString(wrong_dictionary.ExtractValue()));
    EXPECT_EQ(service_.http().Request("/api/benchmark/quality", R"({"mode":"lemma"})").status, 400);
    json::ValueBuilder incomplete(complete);
    incomplete["queries"][0]["judgments"] = json::ValueBuilder(json::Type::kArray);
    workspace_.Write("lemma-quality.json", json::ToString(incomplete.ExtractValue()));
    EXPECT_EQ(service_.http().Request("/api/benchmark/quality", R"({"mode":"lemma"})").status, 400);
}

}  // namespace integration
