#include <barrier>
#include <future>
#include <string>
#include <vector>

#include "product_test.hpp"

namespace integration {

class IndexLifecycleTest : public ProductTest {};

TEST_F(IndexLifecycleTest, StatisticsMatchIndependentCountsAndIndexerOutput) {
    const auto response = service_.http().Request("/api/stats");
    ASSERT_EQ(response.status, 200);
    Assertions::Statistics(response.Json(), corpus_, index_);
    const auto printed = json::FromString(workspace_.Read("index.bin-indexer.stdout"));
    for (const auto* key : {"documents", "terms", "tokens", "positions", "postings", "text_bytes", "index_bytes"}) {
        EXPECT_EQ(response.Json()[key], printed[key]);
    }
    workspace_.Evidence("http-statistics.json", response.body);
}

TEST_F(IndexLifecycleTest, ReplacementUpdatesEveryIndexDependentSectionAndRestartRestoresConfiguredFile) {
    const auto original = workspace_.Read("index.bin");
    const CorpusFixture replacement("replacement");
    const auto second = replacement.Build(workspace_, "replacement.bin");
    const auto loaded = service_.http().Upload(Workspace::ReadFile(second), "Мой индекс B.bin");
    ASSERT_EQ(loaded.status, 200);
    EXPECT_EQ(loaded.Json()["index_name"].As<std::string>(), "Мой индекс B.bin");
    Assertions::Statistics(loaded.Json(), replacement, second);
    EXPECT_EQ(service_.http().Search("машина").Json()["total"].As<int>(), 0);
    const auto search = service_.http().Search("дельфин").Json();
    EXPECT_EQ(search["total"].As<int>(), 2);
    EXPECT_EQ(search["index_name"].As<std::string>(), "Мой индекс B.bin");
    for (const auto& hit : search["results"]) {
        const auto id = hit["id"].As<std::size_t>();
        EXPECT_EQ(hit["title"], replacement.data()["documents"][id]["title"]);
        EXPECT_EQ(hit["url"], replacement.data()["documents"][id]["url"]);
    }
    const auto stats = service_.http().Request("/api/stats").Json();
    Assertions::Statistics(stats, replacement, second);
    const auto zipf = service_.http().Request("/api/analysis/zipf").Json();
    EXPECT_EQ(zipf["index_sha256"], stats["index_sha256"]);
    EXPECT_EQ(zipf["tokens"].As<std::size_t>(), replacement.TokenCount());
    EXPECT_EQ(zipf["points"][0]["term"].As<std::string>(), "дельфин");
    EXPECT_EQ(zipf["points"][0]["frequency"].As<int>(), 2);
    const auto table = service_.http().Request("/api/analysis/zipf?format=tsv");
    EXPECT_NE(table.body.find("дельфин\t2\t"), std::string::npos);
    EXPECT_EQ(table.body.find("машина"), std::string::npos);
    const auto benchmark =
        service_.http().Request("/api/benchmark", R"({"queries":["дельфин"],"repetitions":1})").Json();
    EXPECT_EQ(benchmark["documents"].As<int>(), 2);
    EXPECT_EQ(benchmark["queries"][0]["hits"].As<int>(), 2);
    const auto compression = service_.http().Request("/api/benchmark/compression", R"({"repetitions":1})");
    ASSERT_EQ(compression.status, 200);
    EXPECT_EQ(compression.Json()["index_sha256"], stats["index_sha256"]);
    EXPECT_EQ(compression.Json()["groups"][0]["positions"].As<std::size_t>(), replacement.TokenCount());
    EXPECT_EQ(compression.Json()["compressed_index_bytes"].As<std::size_t>(), std::filesystem::file_size(second));
    const auto jumps = service_.http().Request("/api/benchmark/jumps").Json();
    EXPECT_EQ(jumps["index_sha256"], stats["index_sha256"]);
    const auto invalid_pool = service_.http().Request("/api/benchmark/jumps", R"({"repetitions":1})");
    EXPECT_EQ(invalid_pool.status, 400);
    EXPECT_EQ(invalid_pool.Json()["index_sha256"], stats["index_sha256"]);
    EXPECT_FALSE(service_.http().Request("/api/benchmark/quality").Json()["available"].As<bool>());
    EXPECT_EQ(service_.http().Request("/api/benchmark/quality", "{}").status, 400);
    EXPECT_EQ(workspace_.Read("index.bin"), original);

    service_.Restart();
    EXPECT_EQ(service_.http().Request("/api/stats").Json()["index_name"].As<std::string>(), "index.bin");
    EXPECT_EQ(service_.http().Search("машина").Json()["total"].As<int>(), 3);
    EXPECT_EQ(service_.http().Search("дельфин").Json()["total"].As<int>(), 0);
    EXPECT_TRUE(service_.http().Request("/api/benchmark/quality").Json()["available"].As<bool>());
}

TEST_F(IndexLifecycleTest, InvalidUploadsPreserveTheEntireActiveSnapshot) {
    const auto before = service_.http().Request("/api/stats").Json();
    auto corrupt = workspace_.Read("index.bin");
    corrupt.back() = static_cast<char>(0xff);
    for (const auto& bytes :
         {std::string{}, std::string("invalid"), corrupt, workspace_.Read("index.bin").substr(0, 64)}) {
        const auto response = service_.http().Upload(bytes);
        EXPECT_EQ(response.status, 400);
        EXPECT_TRUE(response.Json().HasMember("error"));
        EXPECT_EQ(service_.http().Request("/api/stats").Json(), before);
        EXPECT_EQ(service_.http().Search("машина").Json()["total"].As<int>(), 3);
        EXPECT_EQ(service_.http().Request("/api/analysis/zipf").Json()["index_sha256"], before["index_sha256"]);
        EXPECT_TRUE(service_.http().Request("/api/benchmark/quality").Json()["available"].As<bool>());
    }
    EXPECT_EQ(service_.http().Request("/api/index/load", "{}").status, 415);
    EXPECT_EQ(service_.http().Upload(std::string(16385, 'x')).status, 413);
    EXPECT_EQ(service_.http().Upload(workspace_.Read("index.bin"), std::string("bad\xff")).status, 400);
    EXPECT_EQ(service_.http().Request("/api/stats").Json(), before);
}

TEST_F(IndexLifecycleTest, StartupFailuresAreReportedAndProcessesExitWithoutBecomingReady) {
    service_.Stop();
    for (const auto* name : {"missing.bin", "truncated.bin"}) {
        if (std::string(name) == "truncated.bin") {
            workspace_.Write(name, "BIDX");
        }
        service_.Configure(workspace_.Path(name), workspace_.Path("index.bin.tsv"));
        const auto result =
            ProcessRunner::Execute(workspace_, name, {SEARCH_SERVICE_EXECUTABLE, "-c", service_.config_path().string()});
        EXPECT_NE(result.exit_code, 0);
        EXPECT_FALSE(result.errors.empty());
        EXPECT_EQ(service_.http().Request("/api/stats").status, 0);
    }
}

TEST_F(IndexLifecycleTest, ConcurrentRequestsRemainInternallyConsistentAcrossReplacement) {
    const CorpusFixture replacement("replacement");
    const auto second = replacement.Build(workspace_, "replacement.bin");
    const auto a = workspace_.Read("index.bin");
    const auto b = Workspace::ReadFile(second);
    std::barrier start(5);
    std::vector<std::future<bool>> readers;
    for (int kind = 0; kind < 4; ++kind) {
        readers.push_back(std::async(std::launch::async, [&, kind] {
            start.arrive_and_wait();
            for (int repetition = 0; repetition < 12; ++repetition) {
                HttpClient::Response response;
                if (kind == 0) {
                    response = service_.http().Search("!несуществующийтерм");
                } else if (kind == 1) {
                    response = service_.http().Request("/api/stats");
                } else if (kind == 2) {
                    response = service_.http().Request("/api/benchmark", R"({"queries":["машина"],"repetitions":1})");
                } else {
                    response = service_.http().Request("/api/analysis/zipf");
                }
                if (response.status != 200) {
                    return false;
                }
                const auto body = response.Json();
                const auto name = body["index_name"].As<std::string>();
                const bool is_b = name == "B.bin";
                if (!is_b && name != "A.bin" && name != "index.bin") {
                    return false;
                }
                const auto& expected = is_b ? replacement : corpus_;
                if (kind == 0) {
                    if (body["total"].As<std::size_t>() != expected.data()["documents"].GetSize()) {
                        return false;
                    }
                    for (const auto& row : body["results"]) {
                        const auto id = row["id"].As<std::size_t>();
                        if (row["title"] != expected.data()["documents"][id]["title"] ||
                            row["url"] != expected.data()["documents"][id]["url"]) {
                            return false;
                        }
                    }
                } else if (kind == 1) {
                    if (body["tokens"].As<std::size_t>() != expected.TokenCount() ||
                        body["index_sha256"].As<std::string>() != userver::crypto::hash::Sha256(is_b ? b : a)) {
                        return false;
                    }
                } else if (kind == 2) {
                    if (body["documents"].As<std::size_t>() != expected.data()["documents"].GetSize() ||
                        body["queries"][0]["hits"].As<int>() != (is_b ? 0 : 3)) {
                        return false;
                    }
                } else if (body["tokens"].As<std::size_t>() != expected.TokenCount() ||
                           body["index_sha256"].As<std::string>() != userver::crypto::hash::Sha256(is_b ? b : a)) {
                    return false;
                }
            }
            return true;
        }));
    }
    start.arrive_and_wait();
    for (int i = 0; i < 6; ++i) {
        ASSERT_EQ(service_.http().Upload(i % 2 == 0 ? b : a, i % 2 == 0 ? "B.bin" : "A.bin").status, 200);
    }
    for (auto& reader : readers) {
        EXPECT_TRUE(reader.get());
    }
    ASSERT_EQ(service_.http().Upload(b, "B.bin").status, 200);
    EXPECT_EQ(service_.http().Search("машина").Json()["total"].As<int>(), 0);
    EXPECT_EQ(service_.http().Request("/api/stats").Json()["documents"].As<int>(), 2);
}

}  // namespace integration
