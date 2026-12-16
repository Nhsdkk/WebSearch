#ifndef SEARCH_INTEGRATION_TESTS_INCLUDE_ASSERTIONS_HPP_
#define SEARCH_INTEGRATION_TESTS_INCLUDE_ASSERTIONS_HPP_

#include <string>
#include <userver/formats/json.hpp>
#include <vector>

#include "corpus_fixture.hpp"

namespace integration {

class Assertions {
   public:
    static std::vector<userver::formats::json::Value> JsonLines(const std::string& bytes);
    static void Search(const userver::formats::json::Value& response, const CorpusFixture& corpus,
                       const userver::formats::json::Value& query);
    static void SameResults(const userver::formats::json::Value& left, const userver::formats::json::Value& right);
    static void Statistics(const userver::formats::json::Value& response, const CorpusFixture& corpus,
                           const std::filesystem::path& index);
    static void Time(const userver::formats::json::Value& value);
};

}  // namespace integration
#endif  // SEARCH_INTEGRATION_TESTS_INCLUDE_ASSERTIONS_HPP_
