#ifndef SEARCH_INTEGRATION_TESTS_INCLUDE_PRODUCT_TEST_HPP_
#define SEARCH_INTEGRATION_TESTS_INCLUDE_PRODUCT_TEST_HPP_

#include <gtest/gtest.h>

#include <filesystem>
#include <string>
#include <userver/crypto/hash.hpp>
#include <userver/formats/json.hpp>
#include <vector>

#include "assertions.hpp"
#include "corpus_fixture.hpp"
#include "service_runner.hpp"

namespace integration {
namespace json = userver::formats::json;

class ProductTest : public ::testing::Test {
   protected:
    void SetUp() override {
        index_ = corpus_.Build(workspace_);
        service_.Start(index_, workspace_.Path("index.bin.tsv"));
        WriteQuality();
    }

    void TearDown() override { service_.Stop(); }

    ProcessResult Cli(const std::string& queries, const std::vector<std::string>& options = {}) {
        std::vector<std::string> arguments{SEARCH_CLI_EXECUTABLE, "search", index_.string()};
        arguments.insert(arguments.end(), options.begin(), options.end());
        return ProcessRunner::Execute(workspace_, "cli-" + std::to_string(++sequence_), std::move(arguments), queries);
    }

    void WriteQuality(bool complete = true) {
        json::ValueBuilder dataset(json::Type::kObject);
        dataset["index_sha256"] = userver::crypto::hash::Sha256(workspace_.Read("index.bin"));
        json::ValueBuilder sample(json::Type::kObject);
        sample["id"] = "forms";
        sample["query"] = "машины";
        sample["intent"] = "Красные машины";
        sample["category"] = "fixture";
        json::ValueBuilder judgments(json::Type::kArray);
        for (std::size_t i = 0; i < 3; ++i) {
            if (!complete && i == 2) {
                continue;
            }
            json::ValueBuilder row(json::Type::kObject);
            row["document_id"] = i;
            row["url"] = corpus_.data()["documents"][i]["url"];
            row["relevant"] = i != 2;
            row["reason"] = i == 2 ? "Синяя машина" : "Красная машина";
            judgments.PushBack(std::move(row));
        }
        sample["judgments"] = std::move(judgments);
        json::ValueBuilder samples(json::Type::kArray);
        samples.PushBack(std::move(sample));
        dataset["queries"] = std::move(samples);
        workspace_.Write("quality.json", json::ToString(dataset.ExtractValue()));
    }

    Workspace workspace_;
    CorpusFixture corpus_;
    std::filesystem::path index_;
    ServiceRunner service_{workspace_};
    unsigned sequence_ = 0;
};

}  // namespace integration
#endif  // SEARCH_INTEGRATION_TESTS_INCLUDE_PRODUCT_TEST_HPP_
