#ifndef WEBSEARCH_SEARCH_ANALYSIS_INCLUDE_JUMP_BENCHMARK_HPP_
#define WEBSEARCH_SEARCH_ANALYSIS_INCLUDE_JUMP_BENCHMARK_HPP_

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "boolean_search/query.hpp"

namespace analysis {

struct JumpBenchmarkOptions {
    std::uint32_t repetitions = 7;
    std::uint32_t batch_size = 10;
    boolsearch::MatchMode mode = boolsearch::MatchMode::kStem;
    std::vector<std::uint32_t> strides = {1, 2, 3, 4, 6, 8, 12, 16, 24, 32, 48, 64, 128, 256, 512, 1024};

    void Validate() const;
};

class JumpBenchmark {
   public:
    struct Pools {
        std::vector<std::string> training;
        std::vector<std::string> test;

        void Validate() const;
    };

    struct QueryResult {
        std::string query;
        std::size_t hits = 0;
        double mean_ms = 0;
        skipping::Counters counters;
    };

    struct PoolResult {
        double mean_ms = 0;
        std::vector<QueryResult> queries;
    };

    struct Candidate {
        std::uint32_t stride = 0;
        std::uint64_t checkpoints = 0;
        std::uint64_t section_bytes = 0;
        double prepare_ms = 0;
        PoolResult training;
    };

    struct Report {
        std::size_t minimum_df = 1;
        std::uint32_t selected_stride = 0;
        PoolResult training_baseline;
        std::vector<Candidate> candidates;
        PoolResult test_baseline;
        PoolResult test_selected;
    };

    Report Run(const indexing::Index& index, const boolsearch::BooleanSearch& search, const Pools& pools,
               const JumpBenchmarkOptions& options = {}) const;

   private:
    using Answers = std::vector<indexing::DocList>;

    static Answers Reference(const indexing::Index& index, const boolsearch::BooleanSearch& search,
                             const std::vector<std::string>& queries, boolsearch::MatchMode mode,
                             std::size_t minimum_df);
    static PoolResult Measure(const boolsearch::BooleanSearch& search, const std::vector<std::string>& queries,
                              const Answers& expected, const JumpBenchmarkOptions& options,
                              boolsearch::SearchOptions execution);
};

}  // namespace analysis
#endif  // WEBSEARCH_SEARCH_ANALYSIS_INCLUDE_JUMP_BENCHMARK_HPP_
