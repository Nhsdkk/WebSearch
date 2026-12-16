#include <cmath>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "product_test.hpp"

namespace integration {

class AnalysisWorkflowTest : public ProductTest {};

TEST_F(AnalysisWorkflowTest, ZipfJsonAndFullDownloadMatchIndependentOccurrenceCounts) {
    const auto response = service_.http().Request("/api/analysis/zipf");
    ASSERT_EQ(response.status, 200);
    const auto report = response.Json();
    EXPECT_TRUE(report["available"].As<bool>());
    EXPECT_EQ(report["tokens"].As<std::size_t>(), corpus_.TokenCount());
    auto terms = corpus_.Terms();
    for (std::size_t i = 1; i < terms.size(); ++i) {
        for (auto j = i; j > 0; --j) {
            const auto& a = terms[j];
            const auto& b = terms[j - 1];
            if (a.frequency < b.frequency || (a.frequency == b.frequency && a.text >= b.text)) {
                break;
            }
            std::swap(terms[j], terms[j - 1]);
        }
    }
    ASSERT_EQ(report["points"].GetSize(), terms.size());
    EXPECT_EQ(report["terms"].As<std::size_t>(), terms.size());
    EXPECT_EQ(report["fit_ranks"].As<std::size_t>(), terms.size());
    const auto download = service_.http().Request("/api/analysis/zipf?format=tsv");
    ASSERT_EQ(download.status, 200);
    EXPECT_NE(download.content_type.find("text/tab-separated-values"), std::string::npos);
    std::istringstream input(download.body);
    std::string line;
    ASSERT_TRUE(static_cast<bool>(std::getline(input, line)));
    EXPECT_EQ(line, "rank\tterm\tfrequency\tzipf\tmandelbrot");
    std::size_t sum = 0;
    for (std::size_t i = 0; i < terms.size(); ++i) {
        ASSERT_TRUE(static_cast<bool>(std::getline(input, line)));
        std::istringstream fields(line);
        std::string rank;
        std::string term;
        std::string frequency;
        std::getline(fields, rank, '\t');
        std::getline(fields, term, '\t');
        std::getline(fields, frequency, '\t');
        EXPECT_EQ(std::stoull(rank), i + 1);
        EXPECT_EQ(term, terms[i].text);
        EXPECT_EQ(std::stoull(frequency), terms[i].frequency);
        const auto point = report["points"][i];
        EXPECT_EQ(point["rank"].As<std::size_t>(), i + 1);
        EXPECT_EQ(point["term"].As<std::string>(), term);
        EXPECT_EQ(point["frequency"].As<std::size_t>(), terms[i].frequency);
        for (const auto* key : {"zipf", "mandelbrot"}) {
            std::string predicted;
            std::getline(fields, predicted, '\t');
            EXPECT_TRUE(std::isfinite(point[key].As<double>()));
            EXPECT_NEAR(std::stod(predicted), point[key].As<double>(), 1e-9);
        }
        sum += terms[i].frequency;
    }
    EXPECT_EQ(sum, corpus_.TokenCount());
    EXPECT_FALSE(static_cast<bool>(std::getline(input, line)));
    EXPECT_EQ(service_.http().Request("/api/analysis/zipf?format=jsonl").status, 400);
    EXPECT_EQ(service_.http().Upload("broken").status, 400);
    EXPECT_EQ(service_.http().Request("/api/analysis/zipf").Json(), report);
    workspace_.Evidence("zipf.json", response.body);
    workspace_.Evidence("zipf.tsv", download.body);
}

TEST_F(AnalysisWorkflowTest, EmptyCollectionHasZeroStatisticsEmptySearchAndNoFittedModels) {
    index_ = CorpusFixture::Pagination(workspace_, 0);
    const auto uploaded = service_.http().Upload(Workspace::ReadFile(index_), "empty.bin");
    ASSERT_EQ(uploaded.status, 200);
    const auto stats = uploaded.Json();
    for (const auto* key : {"documents", "terms", "stem_terms", "tokens", "positions", "postings", "text_bytes"}) {
        EXPECT_EQ(stats[key].As<int>(), 0);
    }
    for (const auto* key :
         {"average_term_characters", "average_token_characters", "average_positions_per_term",
          "average_positions_per_posting", "ms_per_document", "ms_per_kib", "documents_per_second", "kib_per_second"}) {
        EXPECT_DOUBLE_EQ(stats[key].As<double>(), 0);
    }
    EXPECT_EQ(service_.http().Search("!missing").Json()["total"].As<int>(), 0);
    const auto cli = Cli("!missing\n");
    EXPECT_EQ(cli.exit_code, 0);
    EXPECT_EQ(Assertions::JsonLines(cli.output)[0]["results"].GetSize(), 0);
    const auto zipf = service_.http().Request("/api/analysis/zipf").Json();
    EXPECT_TRUE(zipf["available"].As<bool>());
    EXPECT_EQ(zipf["points"].GetSize(), 0);
    EXPECT_TRUE(zipf["zipf"].IsNull());
    EXPECT_TRUE(zipf["mandelbrot"].IsNull());
    EXPECT_EQ(service_.http().Request("/api/analysis/zipf?format=tsv").body,
              "rank\tterm\tfrequency\tzipf\tmandelbrot\n");
}

TEST_F(AnalysisWorkflowTest, SearchBenchmarkCountsAgreeWithTheSearchBusinessContract) {
    const auto settings = service_.http().Request("/api/benchmark");
    ASSERT_EQ(settings.status, 200);
    EXPECT_EQ(settings.Json()["queries"].GetSize(), 2);
    const auto response = service_.http().Request(
        "/api/benchmark", R"({"queries":["красная && машина","красная машина","«что где когда»",)"
                          R"("«что где когда»/5","машина !большая"],"mode":"exact","repetitions":1})");
    ASSERT_EQ(response.status, 200);
    const auto report = response.Json();
    const std::vector<int> counts{2, 3, 1, 2, 2};
    EXPECT_EQ(report["mode"].As<std::string>(), "exact");
    EXPECT_EQ(report["timed_executions"].As<int>(), 5);
    ASSERT_EQ(report["queries"].GetSize(), counts.size());
    for (std::size_t i = 0; i < counts.size(); ++i) {
        EXPECT_EQ(report["queries"][i]["hits"].As<int>(), counts[i]);
        for (const auto* key : {"min_ms", "mean_ms", "max_ms"}) {
            Assertions::Time(report["queries"][i][key]);
        }
    }
    workspace_.Evidence("benchmark-search.json", response.body);
}

TEST_F(AnalysisWorkflowTest, TokenizerUsesConfiguredCorpusAndRetainsItAfterIndexReplacement) {
    const auto configuration = service_.http().Request("/api/benchmark/tokenizer");
    ASSERT_EQ(configuration.status, 200);
    const auto original_name = configuration.Json()["corpus"].As<std::string>();
    EXPECT_EQ(original_name, "index.bin.tsv");
    for (int pass = 0; pass < 2; ++pass) {
        if (pass == 1) {
            const auto replacement = CorpusFixture("replacement").Build(workspace_, "other.bin");
            ASSERT_EQ(service_.http().Upload(Workspace::ReadFile(replacement)).status, 200);
        }
        const auto response = service_.http().Request("/api/benchmark/tokenizer", R"({"repetitions":1})");
        ASSERT_EQ(response.status, 200);
        const auto report = response.Json();
        EXPECT_EQ(report["corpus"].As<std::string>(), original_name);
        ASSERT_EQ(report["samples"].GetSize(), 3);
        const std::vector<std::size_t> counts{1, 1, 8};
        for (std::size_t i = 0; i < counts.size(); ++i) {
            std::size_t bytes = 0;
            std::size_t tokens = 0;
            std::size_t characters = 0;
            for (std::size_t d = 0; d < counts[i]; ++d) {
                const auto doc = corpus_.data()["documents"][d];
                bytes += doc["title"].As<std::string>().size() + doc["text"].As<std::string>().size();
                tokens += doc["tokens"].GetSize();
                for (const auto& token : doc["tokens"]) {
                    characters += CorpusFixture::Characters(token.As<std::string>());
                }
            }
            const auto sample = report["samples"][i];
            EXPECT_EQ(sample["documents"].As<std::size_t>(), counts[i]);
            EXPECT_EQ(sample["text_bytes"].As<std::size_t>(), bytes);
            EXPECT_EQ(sample["tokens"].As<std::size_t>(), tokens);
            EXPECT_NEAR(sample["average_token_characters"].As<double>(), characters / static_cast<double>(tokens), 1e-9);
            EXPECT_EQ(sample["runs"].GetSize(), 1);
            const auto ms = sample["tokenization_mean_ms"].As<double>();
            Assertions::Time(sample["tokenization_mean_ms"]);
            Assertions::Time(sample["total_mean_ms"]);
            EXPECT_NEAR(sample["ms_per_kib"].As<double>(), ms / (bytes / 1024.0), 1e-9);
            if (ms > 0) {
                EXPECT_NEAR(sample["kib_per_second"].As<double>(), bytes / 1024.0 / (ms / 1000), 1e-6);
            }
        }
        workspace_.Evidence(pass == 0 ? "benchmark-tokenizer.json" : "benchmark-tokenizer-after-upload.json",
                            response.body);
    }
}

TEST_F(AnalysisWorkflowTest, CompressionTraversesEveryPositionAndPartitionsFrequencyGroups) {
    EXPECT_TRUE(service_.http().Request("/api/benchmark/compression").Json()["available"].As<bool>());
    const auto response = service_.http().Request("/api/benchmark/compression", R"({"repetitions":1})");
    ASSERT_EQ(response.status, 200);
    const auto report = response.Json();
    EXPECT_EQ(report["compressed_index_bytes"].As<std::size_t>(), std::filesystem::file_size(index_));
    EXPECT_GT(report["raw_index_bytes"].As<std::size_t>(), report["compressed_index_bytes"].As<std::size_t>());
    ASSERT_EQ(report["groups"].GetSize(), 4);
    const auto all = report["groups"][0];
    EXPECT_EQ(all["terms"].As<std::size_t>(), corpus_.Terms().size());
    EXPECT_EQ(all["postings"].As<std::size_t>(), corpus_.PostingCount());
    EXPECT_EQ(all["positions"].As<std::size_t>(), corpus_.TokenCount());
    for (const auto* key : {"terms", "postings", "positions"}) {
        std::size_t sum = 0;
        for (std::size_t i = 1; i < 4; ++i) {
            sum += report["groups"][i][key].As<std::size_t>();
        }
        EXPECT_EQ(sum, all[key].As<std::size_t>());
    }
    for (const auto& group : report["groups"]) {
        Assertions::Time(group["raw_scan_ms"]);
        Assertions::Time(group["compressed_scan_ms"]);
    }
    workspace_.Evidence("benchmark-compression.json", response.body);
}

TEST_F(AnalysisWorkflowTest, JumpSelectionUsesTrainingAndLeavesTheActiveIndexUnchanged) {
    const auto before = service_.http().Request("/api/stats").Json();
    const auto config = service_.http().Request("/api/benchmark/jumps").Json();
    EXPECT_EQ(config["training_queries"].GetSize(), 1);
    EXPECT_EQ(config["test_queries"].GetSize(), 1);
    const auto response = service_.http().Request(
        "/api/benchmark/jumps", R"({"strides":[1,4,24],"repetitions":1,"batch_size":1,"mode":"exact"})");
    ASSERT_EQ(response.status, 200) << response.body;
    const auto report = response.Json();
    ASSERT_EQ(report["candidates"].GetSize(), 3);
    EXPECT_TRUE(report["selected_by_training_only"].As<bool>());
    std::size_t winner = 0;
    for (std::size_t i = 0; i < 3; ++i) {
        const auto candidate = report["candidates"][i];
        Assertions::Time(candidate["prepare_ms"]);
        Assertions::Time(candidate["training"]["mean_ms"]);
        EXPECT_EQ(candidate["training"]["queries"][0]["hits"].As<int>(), 3);
        if (candidate["training"]["mean_ms"].As<double>() <
            report["candidates"][winner]["training"]["mean_ms"].As<double>()) {
            winner = i;
        }
    }
    EXPECT_EQ(report["selected_stride"], report["candidates"][winner]["stride"]);
    EXPECT_EQ(report["test_baseline"]["queries"][0]["hits"].As<int>(), 2);
    EXPECT_EQ(report["test_selected"]["queries"][0]["hits"].As<int>(), 2);
    EXPECT_EQ(service_.http().Request("/api/stats").Json(), before);
    workspace_.Evidence("benchmark-jumps.json", response.body);
}

TEST_F(AnalysisWorkflowTest, QualityUsesBoundJudgmentsAndRejectsMismatchesAndMissingCoverage) {
    EXPECT_TRUE(service_.http().Request("/api/benchmark/quality").Json()["available"].As<bool>());
    const auto response = service_.http().Request("/api/benchmark/quality", R"({"repetitions":1})");
    ASSERT_EQ(response.status, 200) << response.body;
    const auto report = response.Json();
    EXPECT_EQ(report["evaluation_order"].As<std::string>(), "document_id");
    EXPECT_EQ(report["query_semantics"].As<std::string>(), "boolean");
    ASSERT_EQ(report["queries"].GetSize(), 1);
    EXPECT_EQ(report["queries"][0]["exact"]["total"].As<int>(), 0);
    EXPECT_EQ(report["queries"][0]["stem"]["total"].As<int>(), 3);
    EXPECT_DOUBLE_EQ(report["macro"]["exact_p_at20"].As<double>(), 0);
    EXPECT_DOUBLE_EQ(report["macro"]["stem_p_at20"].As<double>(), 0.1);
    EXPECT_DOUBLE_EQ(report["macro"]["stem_pool_recall_at20"].As<double>(), 1);
    Assertions::Time(report["queries"][0]["exact"]["mean_ms"]);
    Assertions::Time(report["queries"][0]["stem"]["mean_ms"]);
    workspace_.Evidence("benchmark-quality.json", response.body);

    json::ValueBuilder wrong(json::FromString(workspace_.Read("quality.json")));
    wrong["index_sha256"] = "wrong";
    workspace_.Write("quality.json", json::ToString(wrong.ExtractValue()));
    EXPECT_FALSE(service_.http().Request("/api/benchmark/quality").Json()["available"].As<bool>());
    EXPECT_EQ(service_.http().Request("/api/benchmark/quality", "{}").status, 400);
    WriteQuality(false);
    EXPECT_EQ(service_.http().Request("/api/benchmark/quality", "{}").status, 400);
    WriteQuality();
    EXPECT_EQ(service_.http().Request("/api/benchmark/quality", "{}").status, 200);
}

TEST_F(AnalysisWorkflowTest, EveryBenchmarkRejectsMalformedOptionsAndRemainsUsable) {
    for (const auto* route : {"/api/benchmark", "/api/benchmark/tokenizer", "/api/benchmark/compression",
                              "/api/benchmark/jumps", "/api/benchmark/quality"}) {
        SCOPED_TRACE(route);
        for (const auto* body : {"[]", "{bad", R"({"repetitions":0})", R"({"repetitions":101})"}) {
            const auto response = service_.http().Request(route, body);
            EXPECT_EQ(response.status, 400) << response.body;
            EXPECT_TRUE(response.Json().HasMember("error"));
        }
        EXPECT_EQ(service_.http().Request(route).status, 200);
    }
    for (const auto* body : {R"({"mode":"other"})", R"({"queries":[]})"}) {
        EXPECT_EQ(service_.http().Request("/api/benchmark", body).status, 400);
    }
    EXPECT_EQ(service_.http().Request("/api/benchmark/jumps", R"({"strides":[0]})").status, 400);
    EXPECT_EQ(service_.http().Request("/api/benchmark/jumps", R"({"strides":[1,1]})").status, 400);
    EXPECT_EQ(service_.http().Search("машина").Json()["total"].As<int>(), 3);
}

}  // namespace integration
