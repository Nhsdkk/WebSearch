#include <curl/curl.h>
#include <gtest/gtest.h>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <future>
#include <iostream>
#include <iterator>
#include <limits>
#include <memory>
#include <new>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <userver/formats/json/serialize.hpp>
#include <userver/formats/json/value_builder.hpp>
#include <userver/formats/parse/common_containers.hpp>
#include <userver/formats/yaml/serialize.hpp>
#include <userver/formats/yaml/value_builder.hpp>
#include <utility>
#include <vector>

#include "index_loader.hpp"
#include "index_saver.hpp"
#include "test_files.hpp"
#include "test_process.hpp"

namespace {
using search_test::TestFiles;
using search_test::TestProcess;
namespace json = userver::formats::json;
namespace yaml = userver::formats::yaml;
using namespace std::chrono_literals;

class HttpClient {
   public:
    struct Response {
        long status = 0;
        std::string body;

        json::Value Json() const { return json::FromString(body); }
    };

    explicit HttpClient(std::string socket) : socket_(std::move(socket)) {
        Check(curl_global_init(CURL_GLOBAL_DEFAULT));
    }

    HttpClient(const HttpClient&) = delete;
    HttpClient& operator=(const HttpClient&) = delete;

    ~HttpClient() { curl_global_cleanup(); }

    Response Request(const std::string& path, std::optional<std::string_view> payload = std::nullopt,
                     std::string_view content_type = "application/json") const {
        auto request = MakeHandle();
        const std::string url = "http://localhost" + path;
        Response response;
        const auto receive = +[](char* data, std::size_t size, std::size_t count, void* out) -> std::size_t {
            try {
                static_cast<std::string*>(out)->append(data, size * count);
                return size * count;
            } catch (...) {
                return 0;
            }
        };
        Check(curl_easy_setopt(request.get(), CURLOPT_URL, url.c_str()));
        Check(curl_easy_setopt(request.get(), CURLOPT_UNIX_SOCKET_PATH, socket_.c_str()));
        Check(curl_easy_setopt(request.get(), CURLOPT_NOPROXY, "*"));
        Check(curl_easy_setopt(request.get(), CURLOPT_TIMEOUT_MS, 2000L));
        Check(curl_easy_setopt(request.get(), CURLOPT_NOSIGNAL, 1L));
        Check(curl_easy_setopt(request.get(), CURLOPT_WRITEFUNCTION, receive));
        Check(curl_easy_setopt(request.get(), CURLOPT_WRITEDATA, &response.body));
        std::unique_ptr<curl_slist, decltype(&curl_slist_free_all)> headers(nullptr, curl_slist_free_all);
        if (payload) {
            const auto header = "Content-Type: " + std::string(content_type);
            headers.reset(curl_slist_append(nullptr, header.c_str()));
            if (!headers) {
                throw std::bad_alloc();
            }
            Check(curl_easy_setopt(request.get(), CURLOPT_HTTPHEADER, headers.get()));
            Check(
                curl_easy_setopt(request.get(), CURLOPT_POSTFIELDSIZE_LARGE, static_cast<curl_off_t>(payload->size())));
            Check(curl_easy_setopt(request.get(), CURLOPT_POSTFIELDS, payload->data()));
        }

        const auto error = curl_easy_perform(request.get());
        if (error == CURLE_COULDNT_CONNECT) {
            return response;
        }
        Check(error);
        Check(curl_easy_getinfo(request.get(), CURLINFO_RESPONSE_CODE, &response.status));
        return response;
    }

    Response Search(const std::string& query, std::string_view page = "1") const {
        return Request("/api/search?q=" + Encode(query) + "&page=" + std::string(page));
    }

    Response Upload(std::string_view bytes, const std::string& name = "uploaded.bin") const {
        return Request("/api/index/load?filename=" + Encode(name), bytes, "application/octet-stream");
    }

   private:
    static std::string Encode(const std::string& text) {
        auto request = MakeHandle();
        std::unique_ptr<char, decltype(&curl_free)> encoded(curl_easy_escape(request.get(), text.c_str(), 0), curl_free);
        if (!encoded) {
            throw std::bad_alloc();
        }
        return encoded.get();
    }

    using Handle = std::unique_ptr<CURL, decltype(&curl_easy_cleanup)>;

    static Handle MakeHandle() {
        Handle handle(curl_easy_init(), curl_easy_cleanup);
        if (!handle) {
            throw std::runtime_error("Cannot initialize curl request");
        }
        return handle;
    }

    static void Check(CURLcode code) {
        if (code != CURLE_OK) {
            throw std::runtime_error(curl_easy_strerror(code));
        }
    }

    std::string socket_;
};

class WebApiTest : public ::testing::Test {
   protected:
    void SetUp() override {
        std::string corpus;
        for (int i = 0; i < 55; ++i) {
            const auto id = std::to_string(i);
            const auto title = i == 0 ? "<Первая>" : "Документ " + id;
            corpus += title + "\thttps://example.test/" + id + "\tмашина\n";
        }
        corpus += "Велосипед\thttps://example.test/55\tсиний велосипед\n";
        const auto input = files_.Write("corpus.tsv", corpus);
        const auto index = files_.Path("corpus.bin");
        TestProcess indexer({SEARCH_INDEXER_EXECUTABLE, input.string(), index.string()}, files_.Path("indexer.log"));
        ASSERT_EQ(indexer.WaitFor(5s), 0) << files_.Read("indexer.log");

        const std::string source = SEARCH_SOURCE_DIR;
        yaml::ValueBuilder config(yaml::blocking::FromFile(source + "/service/static_config.yaml"));
        auto components = config["components_manager"]["components"];
        components["handler-load-index"]["max_request_size"] = 16384;
        auto listener = components["server"]["listener"];
        for (const auto* key : {"address", "address#env", "address#fallback", "port", "port#env", "port#fallback"}) {
            listener.Remove(key);
        }
        listener["unix-socket"] = files_.Path("http").string();
        auto search_index = components["search-index"];
        search_index.Remove("index-path#env");
        search_index.Remove("index-path#fallback");
        search_index["index-path"] = index.string();
        search_index.Remove("tokenizer-corpus-path#env");
        search_index.Remove("tokenizer-corpus-path#fallback");
        search_index["tokenizer-corpus-path"] = input.string();
        search_index.Remove("quality-dataset-path#env");
        search_index.Remove("quality-dataset-path#fallback");
        search_index["quality-dataset-path"] = files_.Path("quality.json").string();
        search_index["jump-training-path"] = files_.Write("jump-train.txt", "машина && документ\n").string();
        search_index["jump-test-path"] = files_.Write("jump-test.txt", "машина && первая\n").string();
        search_index["benchmark-queries-path"] = files_.Write("queries.txt", "машина\n!машина\n").string();
        search_index["frontend-path"] = source + "/service/frontend/index.html";

        const auto config_path = files_.Write("config.yaml", yaml::ToString(config.ExtractValue()));
        server_.emplace(std::vector<std::string>{SEARCH_SERVICE_EXECUTABLE, "-c", config_path.string()},
                        files_.Path("server.log"));

        const auto deadline = std::chrono::steady_clock::now() + 15s;
        while (std::chrono::steady_clock::now() < deadline) {
            if (const auto status = server_->WaitFor(0ms)) {
                FAIL() << "Service exited with status " << *status << '\n' << files_.Read("server.log");
            }
            const auto ready = http_.Request("/api/stats");
            if (ready.status == 200) {
                json::ValueBuilder dataset(json::Type::kObject);
                dataset["index_sha256"] = ready.Json()["index_sha256"].As<std::string>();
                json::ValueBuilder sample(json::Type::kObject);
                sample["id"] = "q1";
                sample["query"] = "машина";
                sample["intent"] = "Vehicle documents";
                sample["category"] = "fixture";
                json::ValueBuilder judgments(json::Type::kArray);
                for (int i = 0; i < 20; ++i) {
                    json::ValueBuilder judgment(json::Type::kObject);
                    judgment["document_id"] = i;
                    judgment["url"] = "https://example.test/" + std::to_string(i);
                    judgment["relevant"] = true;
                    judgment["reason"] = "Vehicle text";
                    judgments.PushBack(std::move(judgment));
                }
                sample["judgments"] = std::move(judgments);
                json::ValueBuilder queries(json::Type::kArray);
                queries.PushBack(std::move(sample));
                dataset["queries"] = std::move(queries);
                files_.Write("quality.json", json::ToString(dataset.ExtractValue()));
                return;
            }
            std::this_thread::sleep_for(50ms);
        }
        FAIL() << "Service did not become ready\n" << files_.Read("server.log");
    }

    void TearDown() override {
        server_.reset();
        if (HasFailure() && std::filesystem::exists(files_.Path("server.log"))) {
            std::cerr << files_.Read("server.log");
        }
    }

    TestFiles files_;
    HttpClient http_{files_.Path("http").string()};
    std::optional<TestProcess> server_;
};

TEST_F(WebApiTest, ServesFrontendAndIndexStatistics) {
    const auto page = http_.Request("/");
    ASSERT_EQ(page.status, 200);
    EXPECT_NE(page.body.find("id=\"search-form\""), std::string::npos);
    EXPECT_NE(page.body.find("id=\"benchmark-form\""), std::string::npos);
    EXPECT_NE(page.body.find("id=\"index-form\""), std::string::npos);

    const auto response = http_.Request("/api/stats");
    ASSERT_EQ(response.status, 200);
    const auto stats = response.Json();
    EXPECT_EQ(stats["documents"].As<int>(), 56);
    EXPECT_EQ(stats["index_name"].As<std::string>(), "corpus.bin");
    EXPECT_GT(stats["terms"].As<int>(), 1);
    EXPECT_GE(stats["load_ms"].As<double>(), 0);
    EXPECT_GT(stats["average_token_characters"].As<double>(), 0);
    EXPECT_GT(stats["average_term_characters"].As<double>(), 0);
    const auto seconds = stats["total_seconds"].As<double>();
    EXPECT_GT(seconds, 0);
    EXPECT_GE(stats["build_ms"].As<double>(), 0);
    EXPECT_GE(stats["write_ms"].As<double>(), 0);
    EXPECT_NEAR(seconds * 1000, stats["build_ms"].As<double>() + stats["write_ms"].As<double>(), 1e-9);
    EXPECT_NEAR(stats["ms_per_document"].As<double>(), seconds * 1000 / 56, 1e-9);
    EXPECT_NEAR(stats["ms_per_kib"].As<double>(), seconds * 1000 / (stats["text_bytes"].As<double>() / 1024), 1e-9);
    const auto printed = json::FromString(files_.Read("indexer.log"));
    for (const auto* key : {"terms", "average_term_characters", "build_ms", "write_ms", "total_seconds",
                            "ms_per_document", "ms_per_kib", "documents_per_second", "kib_per_second"}) {
        SCOPED_TRACE(key);
        EXPECT_NEAR(stats[key].As<double>(), printed[key].As<double>(), 1e-6);
    }
    EXPECT_EQ(http_.Request("/missing").status, 404);
}

TEST_F(WebApiTest, PaginatesSearchAndReturnsMetadata) {
    const auto response = http_.Search("машина !синий");
    ASSERT_EQ(response.status, 200);
    const auto first = response.Json();
    EXPECT_EQ(first["total"].As<int>(), 55);
    EXPECT_EQ(first["total_pages"].As<int>(), 2);
    ASSERT_EQ(first["results"].GetSize(), 50);
    const auto result = first["results"][0];
    EXPECT_EQ(result.GetSize(), 4);
    EXPECT_GE(result["score"].As<double>(), 0);
    EXPECT_EQ(result["id"].As<int>(), 0);
    EXPECT_EQ(result["title"].As<std::string>(), "<Первая>");
    EXPECT_EQ(result["url"].As<std::string>(), "https://example.test/0");

    const auto next = http_.Search("машина !синий", "2");
    ASSERT_EQ(next.status, 200);
    const auto results = next.Json()["results"];
    ASSERT_EQ(results.GetSize(), 5);
    for (std::size_t i = 0; i < results.GetSize(); ++i) {
        EXPECT_EQ(results[i]["id"].As<std::size_t>(), 50 + i);
    }

    const auto last = http_.Search("машина", std::to_string(std::numeric_limits<std::uint64_t>::max()));
    ASSERT_EQ(last.status, 200);
    EXPECT_EQ(last.Json()["results"].GetSize(), 0);
}

TEST_F(WebApiTest, EvaluatesQueriesAndRejectsInvalidInput) {
    const auto either = http_.Search("(машина || велосипед)");
    ASSERT_EQ(either.status, 200);
    EXPECT_EQ(either.Json()["total"].As<int>(), 56);
    const auto uppercase = http_.Search("МАШИНА");
    ASSERT_EQ(uppercase.status, 200);
    EXPECT_EQ(uppercase.Json()["total"].As<int>(), 55);
    EXPECT_EQ(http_.Search("машина ||").status, 400);
    EXPECT_EQ(http_.Search("машина", "0").status, 400);
    EXPECT_EQ(http_.Search("машина", "18446744073709551616").status, 400);
}

TEST_F(WebApiTest, BenchmarksDefaultAndCustomQueries) {
    const auto options = http_.Request("/api/benchmark");
    ASSERT_EQ(options.status, 200);
    const std::vector<std::string> queries{"машина", "!машина"};
    EXPECT_EQ(options.Json()["queries"].As<std::vector<std::string>>(), queries);

    const auto response = http_.Request("/api/benchmark", R"({"repetitions":3})");
    ASSERT_EQ(response.status, 200);
    const auto run = response.Json();
    EXPECT_EQ(run["repetitions"].As<int>(), 3);
    EXPECT_EQ(run["timed_executions"].As<int>(), 6);
    ASSERT_EQ(run["queries"].GetSize(), 2);
    EXPECT_EQ(run["queries"][0]["hits"].As<int>(), 55);
    EXPECT_EQ(run["queries"][1]["hits"].As<int>(), 1);
    for (const auto& row : run["queries"]) {
        const auto minimum = row["min_ms"].As<double>();
        const auto mean = row["mean_ms"].As<double>();
        const auto maximum = row["max_ms"].As<double>();
        EXPECT_GE(minimum, 0);
        EXPECT_LE(minimum, mean + 1e-9);
        EXPECT_LE(mean, maximum + 1e-9);
    }

    const auto custom = http_.Request("/api/benchmark", R"({"queries":["велосипед"],"repetitions":1})");
    ASSERT_EQ(custom.status, 200);
    EXPECT_EQ(custom.Json()["queries"][0]["hits"].As<int>(), 1);
}

TEST_F(WebApiTest, RejectsInvalidBenchmarkPayloads) {
    for (const auto* payload : {R"({"repetitions":0})", R"({"repetitions":101})", R"({"repetitions":1.5})",
                                R"({"queries":[]})", R"({"queries":[42]})", R"({"queries":["машина ||"]})"}) {
        SCOPED_TRACE(payload);
        const auto response = http_.Request("/api/benchmark", payload);
        ASSERT_EQ(response.status, 400);
        EXPECT_TRUE(response.Json().HasMember("error"));
    }
    EXPECT_EQ(http_.Request("/api/benchmark", "{bad json").status, 400);
}

TEST_F(WebApiTest, BenchmarksConfiguredTokenizerCorpus) {
    const auto options = http_.Request("/api/benchmark/tokenizer");
    ASSERT_EQ(options.status, 200);
    EXPECT_EQ(options.Json()["corpus"].As<std::string>(), "corpus.tsv");
    EXPECT_EQ(options.Json()["repetitions"].As<int>(), 3);
    EXPECT_EQ(options.Json()["max_repetitions"].As<int>(), 10);

    const auto response = http_.Request("/api/benchmark/tokenizer", "{}");
    ASSERT_EQ(response.status, 200);
    const auto report = response.Json();
    EXPECT_EQ(report["corpus"].As<std::string>(), "corpus.tsv");
    EXPECT_EQ(report["total_documents"].As<int>(), 56);
    EXPECT_EQ(report["repetitions"].As<int>(), 3);
    EXPECT_EQ(report["warmup_per_sample"].As<int>(), 1);
    const auto samples = report["samples"];
    ASSERT_EQ(samples.GetSize(), 3);
    EXPECT_EQ(samples[0]["documents"].As<int>(), 1);
    EXPECT_EQ(samples[1]["documents"].As<int>(), 6);
    EXPECT_EQ(samples[2]["documents"].As<int>(), 56);
    const auto stats = http_.Request("/api/stats").Json();
    EXPECT_EQ(samples[2]["tokens"].As<int>(), stats["tokens"].As<int>());
    EXPECT_EQ(samples[2]["text_bytes"].As<int>(), stats["text_bytes"].As<int>());
    EXPECT_DOUBLE_EQ(samples[2]["average_token_characters"].As<double>(),
                     stats["average_token_characters"].As<double>());
    for (const auto& sample : samples) {
        EXPECT_EQ(sample["runs"].GetSize(), 3);
        const auto milliseconds = sample["tokenization_mean_ms"].As<double>();
        const auto kib = sample["text_bytes"].As<double>() / 1024;
        EXPECT_GE(milliseconds, 0);
        EXPECT_GE(sample["total_mean_ms"].As<double>(), milliseconds);
        EXPECT_NEAR(sample["ms_per_kib"].As<double>(), milliseconds / kib, 1e-12);
        if (milliseconds > 0) {
            EXPECT_NEAR(sample["kib_per_second"].As<double>(), kib / (milliseconds / 1000), 1e-6);
        }
        EXPECT_DOUBLE_EQ(sample["average_token_bytes"].As<double>(),
                         sample["token_bytes"].As<double>() / sample["tokens"].As<double>());
    }
    const auto custom = http_.Request("/api/benchmark/tokenizer", R"({"repetitions":1})");
    ASSERT_EQ(custom.status, 200);
    EXPECT_EQ(custom.Json()["samples"][2]["runs"].GetSize(), 1);
}

TEST_F(WebApiTest, RejectsInvalidTokenizerBenchmarkPayloads) {
    for (const auto* payload : {"{bad json", "[]", R"({"repetitions":0})", R"({"repetitions":11})",
                                R"({"repetitions":1.5})", R"({"repetitions":-1})"}) {
        SCOPED_TRACE(payload);
        const auto response = http_.Request("/api/benchmark/tokenizer", payload);
        ASSERT_EQ(response.status, 400);
        EXPECT_TRUE(response.Json().HasMember("error"));
    }
}

TEST_F(WebApiTest, ServesConcurrentQueries) {
    // Four callers each issue three requests, as in the previous HTTP suite.
    std::vector<std::future<std::vector<HttpClient::Response>>> callers;
    for (int i = 0; i < 4; ++i) {
        callers.push_back(std::async(std::launch::async, [this] {
            std::vector<HttpClient::Response> responses;
            for (int j = 0; j < 3; ++j) {
                responses.push_back(http_.Search("машина"));
            }
            return responses;
        }));
    }
    for (auto& caller : callers) {
        for (const auto& response : caller.get()) {
            ASSERT_EQ(response.status, 200);
            EXPECT_EQ(response.Json()["total"].As<int>(), 55);
        }
    }
}

TEST_F(WebApiTest, UploadSwitchesSearchStatisticsAndBenchmarks) {
    const auto corpus = files_.Write("replacement.tsv",
                                     "Новая машина\thttps://example.test/new\tмашина\n"
                                     "Новый велосипед\thttps://example.test/bike\tвелосипед\n");
    TestProcess indexer({SEARCH_INDEXER_EXECUTABLE, corpus.string(), files_.Path("replacement.bin").string()},
                        files_.Path("replacement.log"));
    ASSERT_EQ(indexer.WaitFor(5s), 0) << files_.Read("replacement.log");
    const auto bytes = files_.Read("replacement.bin");
    const auto response = http_.Upload(bytes, "Мой индекс.bin");
    ASSERT_EQ(response.status, 200);
    EXPECT_EQ(response.Json()["index_name"].As<std::string>(), "Мой индекс.bin");
    EXPECT_EQ(response.Json()["documents"].As<int>(), 2);
    EXPECT_GT(response.Json()["total_seconds"].As<double>(), 0);
    const auto search = http_.Search("машина").Json();
    EXPECT_EQ(search["index_name"].As<std::string>(), "Мой индекс.bin");
    EXPECT_EQ(search["total"].As<int>(), 1);
    ASSERT_EQ(search["results"].GetSize(), 1);
    EXPECT_EQ(search["results"][0]["title"].As<std::string>(), "Новая машина");
    EXPECT_EQ(search["results"][0]["url"].As<std::string>(), "https://example.test/new");
    EXPECT_EQ(http_.Request("/api/stats").Json()["index_name"].As<std::string>(), "Мой индекс.bin");
    const auto run = http_.Request("/api/benchmark", R"({"repetitions":1})");
    ASSERT_EQ(run.status, 200);
    EXPECT_EQ(run.Json()["index_name"].As<std::string>(), "Мой индекс.bin");
    EXPECT_EQ(run.Json()["documents"].As<int>(), 2);
    EXPECT_EQ(run.Json()["queries"][0]["hits"].As<int>(), 1);
}

TEST_F(WebApiTest, InvalidUploadsPreserveActiveIndex) {
    for (const auto& bytes : {std::string{}, std::string{"invalid"}, files_.Read("corpus.bin").substr(0, 64)}) {
        const auto response = http_.Upload(bytes);
        ASSERT_EQ(response.status, 400);
        EXPECT_TRUE(response.Json().HasMember("error"));
        EXPECT_EQ(http_.Search("машина").Json()["total"].As<int>(), 55);
        EXPECT_EQ(http_.Request("/api/stats").Json()["index_name"].As<std::string>(), "corpus.bin");
    }
    EXPECT_EQ(http_.Request("/api/index/load", "{}").status, 415);
}

TEST_F(WebApiTest, UploadSizeLimitPreservesActiveIndex) {
    EXPECT_EQ(http_.Upload(std::string(20000, 'x')).status, 413);
    EXPECT_EQ(http_.Search("машина").Json()["total"].As<int>(), 55);
}

TEST_F(WebApiTest, AcceptsIndexWithoutTimings) {
    const auto source = indexing::IndexLoader{}.Load(std::string(SEARCH_SOURCE_DIR) + "/data/demo.bin");
    auto statistics = source.statistics();
    statistics.indexing.reset();
    const indexing::Index legacy(source.documents(), source.terms(), statistics);
    indexing::IndexSaver{}.Save(legacy, files_.Path("legacy.bin").string());
    const auto response = http_.Upload(files_.Read("legacy.bin"), "legacy.bin");
    ASSERT_EQ(response.status, 200);
    EXPECT_TRUE(response.Json()["total_seconds"].IsNull());
    EXPECT_EQ(response.Json()["documents"].As<int>(), 5);
    EXPECT_EQ(http_.Search("!несуществующийтерм").Json()["total"].As<int>(), 5);
    EXPECT_EQ(http_.Search("машина").Json()["ranking"].As<std::string>(), "unavailable");
    EXPECT_FALSE(http_.Request("/api/benchmark/compression").Json()["available"].As<bool>());
    EXPECT_EQ(http_.Request("/api/benchmark/compression", "{}").status, 400);
}

TEST_F(WebApiTest, RanksPartialQueriesAndFiltersExplicitBooleanQueries) {
    const auto partial = http_.Search("машина велосипед");
    ASSERT_EQ(partial.status, 200);
    const auto fuzzy = partial.Json();
    EXPECT_EQ(fuzzy["total"].As<int>(), 56);
    EXPECT_EQ(fuzzy["ranking"].As<std::string>(), "tf-idf");
    EXPECT_EQ(fuzzy["query_type"].As<std::string>(), "fuzzy");
    for (std::size_t i = 1; i < fuzzy["results"].GetSize(); ++i) {
        EXPECT_LE(fuzzy["results"][i]["score"].As<double>(), fuzzy["results"][i - 1]["score"].As<double>());
    }
    const auto strict = http_.Search("машина && велосипед").Json();
    EXPECT_EQ(strict["total"].As<int>(), 0);
    EXPECT_EQ(strict["query_type"].As<std::string>(), "boolean");
}

TEST_F(WebApiTest, BenchmarksCompressionOfThePinnedIndexAndValidatesOptions) {
    const auto config = http_.Request("/api/benchmark/compression");
    ASSERT_EQ(config.status, 200);
    EXPECT_TRUE(config.Json()["available"].As<bool>());
    const auto response = http_.Request("/api/benchmark/compression", R"({"repetitions":1})");
    ASSERT_EQ(response.status, 200);
    const auto report = response.Json();
    EXPECT_EQ(report["index_name"].As<std::string>(), "corpus.bin");
    EXPECT_EQ(report["groups"].GetSize(), 4);
    EXPECT_EQ(report["groups"][0]["positions"].As<int>(), http_.Request("/api/stats").Json()["tokens"].As<int>());
    EXPECT_EQ(report["compressed_index_bytes"].As<std::uint64_t>(),
              http_.Request("/api/stats").Json()["index_bytes"].As<std::uint64_t>());
    for (const auto* payload : {"[]", "{bad", "{\"repetitions\":0}", "{\"repetitions\":21}"}) {
        EXPECT_EQ(http_.Request("/api/benchmark/compression", payload).status, 400);
    }
    EXPECT_EQ(http_.Upload("broken").status, 400);
    EXPECT_TRUE(http_.Request("/api/benchmark/compression").Json()["available"].As<bool>());
}

TEST_F(WebApiTest, SearchesQuotedAndOrderedProximityOperandsWithBooleanFilters) {
    const auto corpus = files_.Write("phrases.tsv",
                                     "Игра\thttps://test/0\tчто где когда друзья хрустальная сова\n"
                                     "Игра\thttps://test/1\tчто мы где же когда квн\n"
                                     "Игра\thttps://test/2\tчто где когда друзья\n");
    TestProcess indexer(
        {SEARCH_INDEXER_EXECUTABLE, corpus.string(), files_.Path("phrases.bin").string(), "--skip-stride", "1"},
        files_.Path("phrases.log"));
    ASSERT_EQ(indexer.WaitFor(5s), 0);
    ASSERT_EQ(http_.Upload(files_.Read("phrases.bin"), "phrases.bin").status, 200);
    const auto exact = http_.Search("«что где когда»").Json();
    EXPECT_EQ(exact["total"].As<int>(), 2);
    EXPECT_EQ(exact["query_type"].As<std::string>(), "boolean");
    EXPECT_EQ(exact["ranking"].As<std::string>(), "tf-idf");
    EXPECT_EQ(http_.Search("\"что где когда\" / 5").Json()["total"].As<int>(), 3);
    const auto filtered = http_.Search("«что где когда» && !«хрустальная сова»").Json();
    ASSERT_EQ(filtered["results"].GetSize(), 1);
    EXPECT_EQ(filtered["results"][0]["id"].As<int>(), 2);
    EXPECT_EQ(http_.Search("«что где когда» / -1").status, 400);
    const auto stats = http_.Request("/api/stats").Json();
    EXPECT_EQ(stats["positions"].As<int>(), stats["tokens"].As<int>());
    EXPECT_TRUE(stats["has_saved_jumps"].As<bool>());
    EXPECT_EQ(stats["jump_stride"].As<int>(), 1);
    EXPECT_GT(stats["average_positions_per_term"].As<double>(), 0);
    auto bad = files_.Read("phrases.bin");
    bad.back() = static_cast<char>(0xff);
    EXPECT_EQ(http_.Upload(bad).status, 400);
    EXPECT_EQ(http_.Search("«что где когда»").Json()["total"].As<int>(), 2);
}

TEST_F(WebApiTest, SelectsJumpsOnTrainingBeforeReportingHeldOutResults) {
    const auto config = http_.Request("/api/benchmark/jumps");
    ASSERT_EQ(config.status, 200);
    EXPECT_EQ(config.Json()["training_queries"].GetSize(), 1);
    EXPECT_EQ(config.Json()["test_queries"].GetSize(), 1);
    const auto response = http_.Request("/api/benchmark/jumps", R"({"strides":[1,4],"repetitions":1,"batch_size":1})");
    ASSERT_EQ(response.status, 200) << response.body;
    const auto report = response.Json();
    EXPECT_TRUE(report["selected_by_training_only"].As<bool>());
    EXPECT_EQ(report["candidates"].GetSize(), 2);
    EXPECT_EQ(report["test_baseline"]["queries"][0]["hits"].As<int>(), 1);
    EXPECT_EQ(report["test_selected"]["queries"][0]["hits"].As<int>(), 1);
    for (const auto* body :
         {"[]", "{bad", "{\"strides\":[0]}", "{\"strides\":[1,1]}", "{\"repetitions\":0}", "{\"batch_size\":0}"}) {
        EXPECT_EQ(http_.Request("/api/benchmark/jumps", body).status, 400);
    }
}

TEST_F(WebApiTest, ExposesRankedCollectionFrequenciesAndDownloads) {
    const auto response = http_.Request("/api/analysis/zipf");
    ASSERT_EQ(response.status, 200);
    const auto report = response.Json();
    EXPECT_TRUE(report["available"].As<bool>());
    EXPECT_EQ(report["frequency_kind"].As<std::string>(), "collection_frequency");
    EXPECT_EQ(report["points"].GetSize(), report["terms"].As<std::size_t>());
    EXPECT_EQ(report["points"][0]["frequency"].As<int>(), 55);
    EXPECT_TRUE(report["zipf"].IsObject());
    EXPECT_TRUE(report["mandelbrot"].IsObject());
    const auto table = http_.Request("/api/analysis/zipf?format=tsv");
    ASSERT_EQ(table.status, 200);
    EXPECT_EQ(table.body.find("rank\tterm\tfrequency\tzipf\tmandelbrot\n"), 0);
    EXPECT_EQ(http_.Request("/api/analysis/zipf?format=other").status, 400);
}

TEST_F(WebApiTest, SearchesAndBenchmarksSelectedWordFormMode) {
    const auto path = files_.Write("forms.tsv", "Forms\thttps://example.test/forms\tмашины\n");
    TestProcess indexer({SEARCH_INDEXER_EXECUTABLE, path.string(), files_.Path("forms.bin").string()},
                        files_.Path("forms.log"));
    ASSERT_EQ(indexer.WaitFor(5s), 0);
    ASSERT_EQ(http_.Upload(files_.Read("forms.bin")).status, 200);
    EXPECT_EQ(http_.Search("машина").Json()["total"].As<int>(), 1);
    const auto exact = http_.Request("/api/search?q=%D0%BC%D0%B0%D1%88%D0%B8%D0%BD%D0%B0&mode=exact");
    ASSERT_EQ(exact.status, 200);
    EXPECT_EQ(exact.Json()["total"].As<int>(), 0);
    EXPECT_EQ(exact.Json()["mode"].As<std::string>(), "exact");
    EXPECT_EQ(http_.Request("/api/search?mode=other").status, 400);
    const auto benchmark = http_.Request("/api/benchmark", R"({"queries":["машина"],"mode":"exact","repetitions":1})");
    ASSERT_EQ(benchmark.status, 200);
    EXPECT_EQ(benchmark.Json()["queries"][0]["hits"].As<int>(), 0);
    EXPECT_EQ(benchmark.Json()["mode"].As<std::string>(), "exact");
    EXPECT_EQ(http_.Request("/api/benchmark", R"({"mode":"other"})").status, 400);
    EXPECT_FALSE(http_.Request("/api/benchmark/quality").Json()["available"].As<bool>());
}

TEST_F(WebApiTest, EvaluatesJudgedPoolsAndRejectsMismatchedDataset) {
    const auto config = http_.Request("/api/benchmark/quality");
    ASSERT_EQ(config.status, 200);
    EXPECT_TRUE(config.Json()["available"].As<bool>());
    EXPECT_EQ(config.Json()["repetitions"].As<int>(), 3);
    const auto response = http_.Request("/api/benchmark/quality", R"({"repetitions":1})");
    ASSERT_EQ(response.status, 200);
    const auto report = response.Json();
    EXPECT_EQ(report["queries"].GetSize(), 1);
    EXPECT_DOUBLE_EQ(report["macro"]["exact_p_at20"].As<double>(), 1);
    EXPECT_DOUBLE_EQ(report["macro"]["stem_pool_recall_at20"].As<double>(), 1);
    for (const auto* payload : {"[]", "{bad", R"({"repetitions":0})", R"({"repetitions":101})"}) {
        EXPECT_EQ(http_.Request("/api/benchmark/quality", payload).status, 400);
    }
    auto bytes = files_.Read("quality.json");
    const auto hash = http_.Request("/api/stats").Json()["index_sha256"].As<std::string>();
    bytes.replace(bytes.find(hash), hash.size(), "wrong");
    files_.Write("quality.json", bytes);
    EXPECT_FALSE(http_.Request("/api/benchmark/quality").Json()["available"].As<bool>());
    const auto bad = http_.Request("/api/benchmark/quality", "{}");
    EXPECT_EQ(bad.status, 400);
    EXPECT_TRUE(bad.Json().HasMember("error"));
}

}  // namespace
