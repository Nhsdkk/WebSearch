#include <gtest/gtest.h>

#include <chrono>
#include <string>
#include <userver/formats/json.hpp>
#include <vector>

#include "assertions.hpp"
#include "corpus_fixture.hpp"
#include "process_runner.hpp"
#include "workspace.hpp"

namespace integration {
namespace json = userver::formats::json;

class CliWorkflowTest : public ::testing::Test {
   protected:
    void SetUp() override { index_ = corpus_.Build(workspace_); }
    ProcessResult Run(const std::string& input, const std::vector<std::string>& options = {}) {
        std::vector<std::string> arguments{SEARCH_CLI_EXECUTABLE, index_.string()};
        arguments.insert(arguments.end(), options.begin(), options.end());
        return ProcessRunner::Execute(workspace_, "cli-" + std::to_string(++sequence_), std::move(arguments), input);
    }
    Workspace workspace_;
    CorpusFixture corpus_;
    std::filesystem::path index_;
    unsigned sequence_ = 0;
};

TEST_F(CliWorkflowTest, SearchesEveryBusinessGoldenInBothJumpModes) {
    for (const auto& query : corpus_.data()["cases"]) {
        SCOPED_TRACE(json::ToString(query));
        for (const auto* jumps : {"on", "off"}) {
            const auto result = Run(query["query"].As<std::string>() + "\n",
                                    {"--mode", query["mode"].As<std::string>(), "--jumps", jumps});
            ASSERT_EQ(result.exit_code, 0) << result.errors;
            EXPECT_TRUE(result.errors.empty());
            const auto records = Assertions::JsonLines(result.output);
            ASSERT_EQ(records.size(), 1);
            Assertions::Search(records[0], corpus_, query);
            EXPECT_EQ(records[0]["jumps_enabled"].As<bool>(), std::string(jumps) == "on");
        }
    }
}

TEST_F(CliWorkflowTest, PreservesStreamBoundariesAndEscapesMetadata) {
    const auto result = Run("ёж\r\n\r\nмашина\nёж", {"--mode", "exact"});
    ASSERT_EQ(result.exit_code, 0);
    EXPECT_TRUE(result.errors.empty());
    const auto rows = Assertions::JsonLines(result.output);
    ASSERT_EQ(rows.size(), 4);
    EXPECT_EQ(rows[0]["query"].As<std::string>(), "ёж");
    EXPECT_EQ(rows[1]["query"].As<std::string>(), "");
    EXPECT_EQ(rows[1]["total"].As<int>(), 0);
    EXPECT_EQ(rows[2]["total"].As<int>(), 3);
    EXPECT_EQ(rows[3]["results"][0]["title"].As<std::string>(),
              corpus_.data()["documents"][6]["title"].As<std::string>());
    EXPECT_NE(result.output.find("\\u0009"), std::string::npos);
    EXPECT_NE(result.output.find("\\u000a"), std::string::npos);
    EXPECT_TRUE(Run("").output.empty());
    workspace_.Evidence("cli-stream.jsonl", result.output);
}

TEST_F(CliWorkflowTest, ContinuesAfterSyntaxLimitsAndInvalidUtf8WithExitCodeTwo) {
    const std::vector<std::string> errors{"машина ||", "«что", "«что» / -1", std::string("bad\xff"),
                                          std::string(65537, 'x')};
    std::string input;
    for (const auto& query : errors) {
        input += query + "\nмашина\n";
    }
    const auto result = Run(input);
    EXPECT_EQ(result.exit_code, 2);
    EXPECT_TRUE(result.errors.empty());
    const auto rows = Assertions::JsonLines(result.output);
    ASSERT_EQ(rows.size(), errors.size() * 2);
    for (std::size_t i = 0; i < errors.size(); ++i) {
        EXPECT_TRUE(rows[i * 2].HasMember("error"));
        EXPECT_EQ(rows[i * 2 + 1]["total"].As<int>(), 3);
    }
    EXPECT_TRUE(rows[6]["query"].IsNull());
    workspace_.Evidence("cli-errors.jsonl", result.output);
}

TEST_F(CliWorkflowTest, ValidatesRealArgumentsAndStartupDiagnostics) {
    const std::vector<std::vector<std::string>> invalid{{"--mode"},
                                                        {"--mode", "other"},
                                                        {"--jumps", "maybe"},
                                                        {"--jumps"},
                                                        {"--unknown", "x"},
                                                        {"--mode", "stem", "--mode", "exact"},
                                                        {"--jumps", "on", "--jumps", "off"}};
    for (const auto& options : invalid) {
        const auto result = Run("машина\n", options);
        EXPECT_EQ(result.exit_code, 1);
        EXPECT_TRUE(result.output.empty());
        EXPECT_FALSE(result.errors.empty());
    }
    const auto default_mode = Assertions::JsonLines(Run("еж\n").output);
    ASSERT_EQ(default_mode.size(), 1);
    EXPECT_EQ(default_mode[0]["mode"].As<std::string>(), "stem");
    EXPECT_EQ(default_mode[0]["total"].As<int>(), 1);
    EXPECT_EQ(Assertions::JsonLines(Run("еж\n", {"--jumps", "off", "--mode", "exact"}).output)[0]["total"].As<int>(), 0);

    for (const auto* name : {"absent.bin", "broken.bin"}) {
        if (std::string(name) == "broken.bin") {
            workspace_.Write(name, "broken");
        }
        const auto result = ProcessRunner::Execute(workspace_, name,
                                                   {SEARCH_CLI_EXECUTABLE, workspace_.Path(name).string()}, "машина\n");
        EXPECT_EQ(result.exit_code, 1);
        EXPECT_TRUE(result.output.empty());
        EXPECT_FALSE(result.errors.empty());
    }
    const auto help = ProcessRunner::Execute(workspace_, "help", {SEARCH_CLI_EXECUTABLE, "--help"});
    EXPECT_EQ(help.exit_code, 0);
    EXPECT_NE(help.output.find("Usage:"), std::string::npos);
    const auto no_arguments = ProcessRunner::Execute(workspace_, "no-arguments", {SEARCH_CLI_EXECUTABLE});
    EXPECT_EQ(no_arguments.exit_code, 1);
    EXPECT_TRUE(no_arguments.output.empty());
    EXPECT_FALSE(no_arguments.errors.empty());
}

TEST_F(CliWorkflowTest, MatchesIndependentTfIdfIncludingUnequalDfRepeatedQueriesAndTies) {
    const CorpusFixture ranking("ranking");
    index_ = ranking.Build(workspace_, "ranking.bin");
    std::string dump;
    for (const auto& query : ranking.data()["cases"]) {
        SCOPED_TRACE(json::ToString(query));
        const auto result = Run(query["query"].As<std::string>() + "\n", {"--mode", "exact"});
        ASSERT_EQ(result.exit_code, 0);
        const auto rows = Assertions::JsonLines(result.output);
        ASSERT_EQ(rows.size(), 1);
        Assertions::Search(rows[0], ranking, query);
        dump += result.output;
    }
    workspace_.Evidence("cli-ranking.jsonl", dump);
}

TEST_F(CliWorkflowTest, WritesAllResultsBeyondOneWebPage) {
    index_ = CorpusFixture::Pagination(workspace_, 101);
    const auto result = Run("needle\n");
    ASSERT_EQ(result.exit_code, 0);
    const auto rows = Assertions::JsonLines(result.output);
    ASSERT_EQ(rows.size(), 1);
    EXPECT_EQ(rows[0]["total"].As<int>(), 101);
    ASSERT_EQ(rows[0]["results"].GetSize(), 101);
    for (std::size_t i = 0; i < 101; ++i) {
        EXPECT_EQ(rows[0]["results"][i]["id"].As<std::size_t>(), i);
        EXPECT_DOUBLE_EQ(rows[0]["results"][i]["score"].As<double>(), 1);
    }
    workspace_.Evidence("cli-pagination-101.jsonl", result.output);
}

TEST_F(CliWorkflowTest, ReportsRealInputReadFailuresOnStderrWithExitCodeOne) {
    const auto directory = workspace_.Path("input-directory");
    std::filesystem::create_directory(directory);
    ProcessRunner process({SEARCH_CLI_EXECUTABLE, index_.string()}, directory, workspace_.Path("io.stdout"),
                          workspace_.Path("io.stderr"));
    ASSERT_EQ(process.WaitFor(std::chrono::seconds(5)), 1);
    EXPECT_TRUE(workspace_.Read("io.stdout").empty());
    EXPECT_NE(workspace_.Read("io.stderr").find("Cannot read search queries"), std::string::npos);
    EXPECT_EQ(Run("машина\n").exit_code, 0);
}

TEST_F(CliWorkflowTest, IndexerRejectsInvalidSourceBeforeReplacingAnExistingIndex) {
    const auto original = Workspace::ReadFile(index_);
    const std::vector<std::string> invalid{"title\turl\n", "title\turl\tbad\\q\n", "title\turl\tbad\xff\n"};
    for (const auto& bytes : invalid) {
        const auto source = workspace_.Write("invalid.tsv", bytes);
        const auto result = ProcessRunner::Execute(workspace_, "bad-indexer-" + std::to_string(++sequence_),
                                                   {SEARCH_INDEXER_EXECUTABLE, source.string(), index_.string()});
        EXPECT_EQ(result.exit_code, 1);
        EXPECT_TRUE(result.output.empty());
        EXPECT_FALSE(result.errors.empty());
        EXPECT_EQ(Workspace::ReadFile(index_), original);
    }
    EXPECT_EQ(Run("машина\n").exit_code, 0);
}
}  // namespace integration
