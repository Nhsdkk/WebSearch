#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <sstream>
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

    ProcessResult Command(std::vector<std::string> arguments, const std::string& input = {}) {
        arguments.insert(arguments.begin(), SEARCH_CLI_EXECUTABLE);
        return ProcessRunner::Execute(workspace_, "cli-" + std::to_string(++sequence_), std::move(arguments), input);
    }

    ProcessResult Run(const std::string& input, const std::vector<std::string>& options = {}) {
        std::vector<std::string> arguments{"search", index_.string()};
        arguments.insert(arguments.end(), options.begin(), options.end());
        return Command(std::move(arguments), input);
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
                                                        {"--syntax", "other"},
                                                        {"--syntax", "auto", "--syntax", "boolean"},
                                                        {"--output"},
                                                        {"--output", "a", "--output", "b"},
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
        const auto result = ProcessRunner::Execute(
            workspace_, name, {SEARCH_CLI_EXECUTABLE, "search", workspace_.Path(name).string()}, "машина\n");
        EXPECT_EQ(result.exit_code, 1);
        EXPECT_TRUE(result.output.empty());
        EXPECT_FALSE(result.errors.empty());
    }
    const auto help = ProcessRunner::Execute(workspace_, "help", {SEARCH_CLI_EXECUTABLE, "--help"});
    EXPECT_EQ(help.exit_code, 0);
    for (const auto* command : {"index", "search", "study", "tokenize", "zipf", "compression", "jumps"}) {
        EXPECT_NE(help.output.find(std::string("cli ") + command), std::string::npos);
        const auto usage = ProcessRunner::Execute(workspace_, std::string("help-") + command,
                                                  {SEARCH_CLI_EXECUTABLE, command, "--help"});
        EXPECT_EQ(usage.exit_code, 0);
        EXPECT_NE(usage.output.find("Usage:"), std::string::npos);
    }
    const auto unknown = ProcessRunner::Execute(workspace_, "unknown", {SEARCH_CLI_EXECUTABLE, "unknown"});
    EXPECT_EQ(unknown.exit_code, 1);
    EXPECT_TRUE(unknown.output.empty());
    EXPECT_FALSE(unknown.errors.empty());
    const auto no_arguments = ProcessRunner::Execute(workspace_, "no-arguments", {SEARCH_CLI_EXECUTABLE});
    EXPECT_EQ(no_arguments.exit_code, 1);
    EXPECT_TRUE(no_arguments.output.empty());
    EXPECT_FALSE(no_arguments.errors.empty());
}

TEST_F(CliWorkflowTest, SeparatesBooleanAndRankedSyntaxAndWritesTheCompleteDump) {
    const auto automatic = Run("красная машина\n", {"--syntax", "auto", "--mode", "exact"});
    ASSERT_EQ(automatic.exit_code, 0) << automatic.errors;
    EXPECT_EQ(Assertions::JsonLines(automatic.output).at(0)["total"].As<int>(), 3);

    const auto dump = workspace_.Path("strict results.jsonl");
    const auto result = Run("красная машина\nмашина &&\nкрасная && машина\n",
                            {"--mode", "exact", "--syntax", "boolean", "--output", dump.string()});
    ASSERT_EQ(result.exit_code, 2) << result.errors;
    EXPECT_TRUE(result.output.empty());
    const auto rows = Assertions::JsonLines(Workspace::ReadFile(dump));
    ASSERT_EQ(rows.size(), 3);
    EXPECT_EQ(rows[0]["total"].As<int>(), 2);
    EXPECT_EQ(rows[0]["query_type"].As<std::string>(), "boolean");
    EXPECT_TRUE(rows[1].HasMember("error"));
    EXPECT_EQ(rows[0]["results"], rows[2]["results"]);
    const auto original = Workspace::ReadFile(dump);
    const auto invalid = workspace_.Write("invalid-index.bin", "truncated");
    EXPECT_EQ(Command({"search", invalid.string(), "--output", dump.string()}).exit_code, 1);
    EXPECT_EQ(Workspace::ReadFile(dump), original);
    EXPECT_EQ(Run("машина\n", {"--output", index_.string()}).exit_code, 1);
    EXPECT_EQ(Run("машина\n").exit_code, 0);
}

TEST_F(CliWorkflowTest, TokenizationMeasuresDecodedCorpusPrefixes) {
    const auto source = corpus_.CopyTo(workspace_).string();
    const auto result = Command({"tokenize", source, "--repetitions", "1"});
    ASSERT_EQ(result.exit_code, 0) << result.errors;
    EXPECT_NE(result.output.find("\n1\t1\t"), std::string::npos);
    EXPECT_NE(result.output.find("\n10\t1\t"), std::string::npos);
    const auto full =
        "\n100\t8\t" + std::to_string(corpus_.TextBytes()) + "\t" + std::to_string(corpus_.TokenCount()) + "\t";
    EXPECT_NE(result.output.find(full), std::string::npos) << result.output;
    EXPECT_EQ(Command({"tokenize", source, "--repetitions", "0"}).exit_code, 1);
    EXPECT_EQ(Command({"tokenize"}).exit_code, 1);
}

TEST_F(CliWorkflowTest, ZipfExportsAllRanksAndRejectsMissingFrequencies) {
    const auto table = workspace_.Path("ranks.tsv");
    const auto result = Command({"zipf", index_.string(), "--table", table.string()});
    ASSERT_EQ(result.exit_code, 0) << result.errors;
    const auto summary = json::FromString(result.output);
    EXPECT_EQ(summary["terms"].As<std::size_t>(), corpus_.Terms().size());
    EXPECT_EQ(summary["tokens"].As<std::size_t>(), corpus_.TokenCount());
    const auto ranks = Workspace::ReadFile(table);
    EXPECT_TRUE(ranks.starts_with("rank\tterm\tfrequency\tzipf\tmandelbrot\n1\tдокумент\t6\t"));
    EXPECT_EQ(std::count(ranks.begin(), ranks.end(), '\n'), corpus_.Terms().size() + 1);
    EXPECT_EQ(Command({"zipf", index_.string(), "--table", index_.string()}).exit_code, 1);
    const auto legacy = std::filesystem::path(SEARCH_IT_FIXTURES) / "legacy-1.0.bin";
    EXPECT_EQ(Command({"zipf", legacy.string()}).exit_code, 1);
}

TEST_F(CliWorkflowTest, CompressionReportsAllFrequencyGroups) {
    const auto result = Command({"compression", index_.string(), "--repetitions", "1"});
    ASSERT_EQ(result.exit_code, 0) << result.errors;
    const auto full = "\nall\t" + std::to_string(corpus_.Terms().size()) + "\t" +
                      std::to_string(corpus_.PostingCount()) + "\t" + std::to_string(corpus_.TokenCount()) + "\t";
    EXPECT_NE(result.output.find(full), std::string::npos) << result.output;
    for (const std::string name : {"rare", "medium", "frequent"}) {
        EXPECT_NE(result.output.find("\n" + name + "\t"), std::string::npos);
    }
    EXPECT_EQ(Command({"compression", index_.string(), "--repetitions", "2x"}).exit_code, 1);
}

TEST_F(CliWorkflowTest, JumpsComparesTrainingAndHeldOutPoolsWithTheirBaselines) {
    const auto train = workspace_.Write("train.txt", "красная && машина\r\n").string();
    const auto test = workspace_.Write("test.txt", "машина && едет").string();
    const auto result = Command({"jumps", index_.string(), train, test, "--repetitions", "1"});
    ASSERT_EQ(result.exit_code, 0) << result.errors;
    EXPECT_NE(result.output.find("\ntraining\t0\t"), std::string::npos);
    EXPECT_NE(result.output.find("\ntraining\t24\t"), std::string::npos);
    EXPECT_NE(result.output.find("\ntest\t0\t"), std::string::npos);
    EXPECT_NE(result.output.rfind("\ntest\t"), result.output.find("\ntest\t"));
    EXPECT_EQ(Command({"jumps", index_.string(), train, train}).exit_code, 1);
    EXPECT_EQ(Command({"jumps", index_.string(), train}).exit_code, 1);
}

TEST_F(CliWorkflowTest, StudyComparesAllThreeModesOnTheBuiltIndex) {
    const auto queries = workspace_.Write("forms.tsv", "a\tмашинами\n");
    const auto study =
        ProcessRunner::Execute(workspace_, "study", {SEARCH_CLI_EXECUTABLE, "study", index_.string(), queries.string()});
    ASSERT_EQ(study.exit_code, 0) << study.errors;
    std::istringstream rows(study.output);
    std::string line;
    ASSERT_TRUE(std::getline(rows, line));
    EXPECT_EQ(line, "id\tmode\ttotal\tmean_ms\ttop_ids");
    for (const std::string mode : {"exact", "stem", "lemma"}) {
        ASSERT_TRUE(std::getline(rows, line));
        const bool exact = mode == "exact";
        EXPECT_TRUE(line.starts_with("a\t" + mode + (exact ? "\t0\t" : "\t3\t"))) << line;
        EXPECT_TRUE(line.ends_with(exact ? "\t" : "\t0,1,2")) << line;
    }
    EXPECT_FALSE(std::getline(rows, line));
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
    ProcessRunner process({SEARCH_CLI_EXECUTABLE, "search", index_.string()}, directory, workspace_.Path("io.stdout"),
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
                                                   {SEARCH_CLI_EXECUTABLE, "index", source.string(), index_.string()});
        EXPECT_EQ(result.exit_code, 1);
        EXPECT_TRUE(result.output.empty());
        EXPECT_FALSE(result.errors.empty());
        EXPECT_EQ(Workspace::ReadFile(index_), original);
    }
    EXPECT_EQ(Run("машина\n").exit_code, 0);
}
}  // namespace integration
