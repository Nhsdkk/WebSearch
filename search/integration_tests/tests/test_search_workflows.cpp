#include <cmath>
#include <cstddef>
#include <filesystem>
#include <string>
#include <vector>

#include "product_test.hpp"

namespace integration {

class SearchWorkflowTest : public ProductTest {};

TEST_F(SearchWorkflowTest, CliAndHttpIndependentlyMatchEveryBusinessGolden) {
    std::string dump;
    std::string cli_dump;
    for (const auto& query : corpus_.data()["cases"]) {
        SCOPED_TRACE(json::ToString(query));
        const auto text = query["query"].As<std::string>();
        const auto mode = query["mode"].As<std::string>();
        const auto process = Cli(text + "\n", {"--mode", mode});
        ASSERT_EQ(process.exit_code, 0) << process.errors;
        EXPECT_TRUE(process.errors.empty());
        const auto rows = Assertions::JsonLines(process.output);
        ASSERT_EQ(rows.size(), 1);
        Assertions::Search(rows[0], corpus_, query);
        const auto response = service_.http().Search(text, "1", mode);
        ASSERT_EQ(response.status, 200) << response.body;
        Assertions::Search(response.Json(), corpus_, query);
        Assertions::SameResults(rows[0], response.Json());
        dump += response.body + "\n";
        cli_dump += process.output;
    }
    workspace_.Evidence("http-search.jsonl", dump);
    workspace_.Evidence("cli-search.jsonl", cli_dump);
}

TEST_F(SearchWorkflowTest, PreservesGoldensAcrossCodecsAndPersistedJumpStrides) {
    for (const auto* encoding : {"raw32", "vbyte"}) {
        for (const auto stride : {0U, 1U, 24U}) {
            SCOPED_TRACE(std::string(encoding) + ":" + std::to_string(stride));
            index_ = corpus_.Build(workspace_, std::string(encoding) + "-" + std::to_string(stride) + ".bin", encoding,
                                   stride);
            ASSERT_EQ(service_.http().Upload(Workspace::ReadFile(index_), "matrix.bin").status, 200);
            const auto stats = service_.http().Request("/api/stats").Json();
            EXPECT_EQ(stats["compression"].As<std::string>(), encoding);
            EXPECT_EQ(stats["has_saved_jumps"].As<bool>(), stride != 0);
            for (const auto& query : corpus_.data()["cases"]) {
                SCOPED_TRACE(json::ToString(query));
                const auto mode = query["mode"].As<std::string>();
                const auto process = Cli(query["query"].As<std::string>() + "\n", {"--mode", mode});
                ASSERT_EQ(process.exit_code, 0);
                const auto rows = Assertions::JsonLines(process.output);
                ASSERT_EQ(rows.size(), 1);
                Assertions::Search(rows[0], corpus_, query);
                const auto response = service_.http().Search(query["query"].As<std::string>(), "1", mode);
                ASSERT_EQ(response.status, 200);
                Assertions::Search(response.Json(), corpus_, query);
                Assertions::SameResults(rows[0], response.Json());
            }
        }
    }
}

TEST_F(SearchWorkflowTest, RanksHttpResultsAgainstIndependentFullVectorTfIdf) {
    const CorpusFixture ranking("ranking");
    index_ = ranking.Build(workspace_, "ranking.bin");
    ASSERT_EQ(service_.http().Upload(Workspace::ReadFile(index_)).status, 200);
    for (const auto& query : ranking.data()["cases"]) {
        SCOPED_TRACE(json::ToString(query));
        const auto response = service_.http().Search(query["query"].As<std::string>(), "1", "exact");
        ASSERT_EQ(response.status, 200);
        Assertions::Search(response.Json(), ranking, query);
    }
}

TEST_F(SearchWorkflowTest, EveryPaginationBoundaryMatchesTheCompleteCliDump) {
    for (const std::size_t count : {0, 1, 49, 50, 51, 100, 101}) {
        SCOPED_TRACE(count);
        index_ = CorpusFixture::Pagination(workspace_, count);
        ASSERT_EQ(service_.http().Upload(Workspace::ReadFile(index_), "pages.bin").status, 200);
        const auto process = Cli("needle\n");
        ASSERT_EQ(process.exit_code, 0);
        const auto cli = Assertions::JsonLines(process.output);
        ASSERT_EQ(cli.size(), 1);
        ASSERT_EQ(cli[0]["results"].GetSize(), count);
        const auto pages = count / 50 + (count % 50 != 0);
        std::size_t seen = 0;
        for (std::size_t page = 1; page <= (pages ? pages : 1); ++page) {
            const auto response = service_.http().Search("needle", std::to_string(page));
            ASSERT_EQ(response.status, 200);
            const auto body = response.Json();
            EXPECT_EQ(body["page"].As<std::size_t>(), page);
            EXPECT_EQ(body["page_size"].As<int>(), 50);
            EXPECT_EQ(body["total"].As<std::size_t>(), count);
            EXPECT_EQ(body["total_pages"].As<std::size_t>(), pages);
            const auto wanted = count - seen < 50 ? count - seen : 50;
            ASSERT_EQ(body["results"].GetSize(), wanted);
            for (const auto& hit : body["results"]) {
                EXPECT_EQ(hit["id"].As<std::size_t>(), seen);
                EXPECT_EQ(hit["title"], cli[0]["results"][seen]["title"]);
                EXPECT_EQ(hit["url"], cli[0]["results"][seen]["url"]);
                EXPECT_DOUBLE_EQ(hit["score"].As<double>(), 1);
                EXPECT_DOUBLE_EQ(hit["score"].As<double>(), cli[0]["results"][seen]["score"].As<double>());
                ++seen;
            }
        }
        EXPECT_EQ(seen, count);
        EXPECT_EQ(service_.http().Search("needle", std::to_string(pages + 1)).Json()["results"].GetSize(), 0);
    }
    for (const auto* page : {"0", "-1", "oops", "18446744073709551616"}) {
        const auto response = service_.http().Search("needle", page);
        EXPECT_EQ(response.status, 400);
        EXPECT_TRUE(response.Json().HasMember("error"));
    }
    EXPECT_EQ(service_.http().Search("needle", "18446744073709551615").status, 200);
}

TEST_F(SearchWorkflowTest, ServesHtmlAndRecoversAfterInvalidSearchRequests) {
    for (const auto* route : {"/", "/?view=benchmark", "/?view=analysis"}) {
        const auto response = service_.http().Request(route);
        ASSERT_EQ(response.status, 200);
        EXPECT_NE(response.content_type.find("text/html"), std::string::npos);
        for (const auto* id :
             {"search-form", "index-form", "stats", "results", "pagination", "benchmark-form", "zipf-chart"}) {
            EXPECT_NE(response.body.find("id=\"" + std::string(id) + "\""), std::string::npos);
        }
    }
    const std::vector<std::string> invalid{"машина ||", "«что", "«что» / -1", std::string("bad\xff"),
                                           std::string(129, '(') + "машина" + std::string(129, ')')};
    for (const auto& query : invalid) {
        const auto response = service_.http().Search(query);
        EXPECT_EQ(response.status, 400);
        EXPECT_NE(response.content_type.find("application/json"), std::string::npos);
        EXPECT_TRUE(response.Json().HasMember("error"));
        EXPECT_EQ(service_.http().Search("машина").Json()["total"].As<int>(), 3);
    }
    EXPECT_EQ(service_.http().Search("машина", "1", "other").status, 400);
    EXPECT_EQ(service_.http().Request("/missing").status, 404);
    const auto default_mode = service_.http().Request("/api/search?q=" + HttpClient::Encode("еж")).Json();
    EXPECT_EQ(default_mode["mode"].As<std::string>(), "stem");
    EXPECT_EQ(default_mode["total"].As<int>(), 1);
}

TEST_F(SearchWorkflowTest, ReadsLegacyVersionsWithExplicitlyUnavailableFeatures) {
    const auto manifest =
        json::FromString(Workspace::ReadFile(std::filesystem::path(SEARCH_IT_FIXTURES) / "legacy.json"));
    for (const auto& version : manifest["files"]) {
        const auto path = std::filesystem::path(SEARCH_IT_FIXTURES) / version["name"].As<std::string>();
        SCOPED_TRACE(path.string());
        const auto bytes = Workspace::ReadFile(path);
        EXPECT_EQ(userver::crypto::hash::Sha256(bytes), version["sha256"].As<std::string>());
        const auto upload = service_.http().Upload(bytes, path.filename().string());
        ASSERT_EQ(upload.status, 200) << upload.body;
        const auto stats = upload.Json();
        EXPECT_EQ(stats["documents"].As<int>(), 3);
        EXPECT_EQ(stats["tokens"].As<int>(), 4);
        EXPECT_EQ(stats["terms"].As<int>(), 2);
        EXPECT_FALSE(stats["has_coordinates"].As<bool>());
        EXPECT_TRUE(stats["positions"].IsNull());
        EXPECT_EQ(stats["total_seconds"].IsNull(), version["minor"].As<int>() == 0);
        EXPECT_EQ(service_.http().Request("/api/analysis/zipf").Json()["available"].As<bool>(),
                  version["minor"].As<int>() == 2);
        EXPECT_FALSE(service_.http().Request("/api/benchmark/compression").Json()["available"].As<bool>());
        EXPECT_FALSE(service_.http().Request("/api/benchmark/jumps").Json()["available"].As<bool>());
        index_ = path;
        for (const auto& query : manifest["cases"]) {
            const auto text = query["query"].As<std::string>();
            const auto process = Cli(text + "\n");
            ASSERT_EQ(process.exit_code, 0);
            const auto rows = Assertions::JsonLines(process.output);
            ASSERT_EQ(rows.size(), 1);
            const auto response = service_.http().Search(text);
            ASSERT_EQ(response.status, 200);
            for (const auto& body : {rows[0], response.Json()}) {
                EXPECT_EQ(body["ranking"].As<std::string>(), "unavailable");
                EXPECT_EQ(body["query_type"].As<std::string>(), "boolean");
                ASSERT_EQ(body["results"].GetSize(), query["ids"].GetSize());
                for (std::size_t i = 0; i < query["ids"].GetSize(); ++i) {
                    EXPECT_EQ(body["results"][i]["id"], query["ids"][i]);
                    EXPECT_TRUE(body["results"][i]["score"].IsNull());
                }
            }
        }
        EXPECT_EQ(service_.http().Search("«a b»").status, 400);
        const auto errors = Cli("«a b»\na\n");
        EXPECT_EQ(errors.exit_code, 2);
        EXPECT_EQ(Assertions::JsonLines(errors.output).size(), 2);
    }
}

}  // namespace integration
