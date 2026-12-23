#include "jump_benchmark.hpp"

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace analysis {
using Clock = std::chrono::steady_clock;

JumpBenchmark::Report JumpBenchmark::Run(const indexing::Index& index, const boolsearch::BooleanSearch& search,
                                         const Pools& pools, const JumpBenchmarkOptions& options) const {
    options.Validate();
    pools.Validate();
    Report report;
    report.minimum_df = index.documents().size() / 100;
    if (report.minimum_df == 0) {
        report.minimum_df = 1;
    }

    const auto training_answers = Reference(index, search, pools.training, options.mode, report.minimum_df);
    report.training_baseline = Measure(search, pools.training, training_answers, options, {.use_jumps = false});
    double best_mean = std::numeric_limits<double>::infinity();
    for (const auto stride : options.strides) {
        const auto start = Clock::now();
        const boolsearch::JumpCatalog catalog(index, search.stems(), stride, &search.lemmas());
        Candidate candidate;
        candidate.stride = stride;
        candidate.prepare_ms = std::chrono::duration<double, std::milli>(Clock::now() - start).count();
        candidate.checkpoints = catalog.OriginalPointCount();
        candidate.section_bytes = 16 + candidate.checkpoints * skipping::SkipPoint::kSize;
        candidate.training = Measure(search, pools.training, training_answers, options, {.catalog = &catalog});
        if (candidate.training.mean_ms < best_mean) {
            best_mean = candidate.training.mean_ms;
            report.selected_stride = stride;
        }
        report.candidates.push_back(std::move(candidate));
    }

    // Freeze the training winner before evaluating any held-out query.
    const auto test_answers = Reference(index, search, pools.test, options.mode, report.minimum_df);
    const boolsearch::JumpCatalog selected(index, search.stems(), report.selected_stride, &search.lemmas());
    report.test_baseline = Measure(search, pools.test, test_answers, options, {.use_jumps = false});
    report.test_selected = Measure(search, pools.test, test_answers, options, {.catalog = &selected});
    return report;
}

JumpBenchmark::Answers JumpBenchmark::Reference(const indexing::Index& index, const boolsearch::BooleanSearch& search,
                                                const std::vector<std::string>& queries, boolsearch::MatchMode mode,
                                                std::size_t minimum_df) {
    Answers answers;
    for (const auto& query : queries) {
        const auto parsed = search.Evaluate(query, mode, false, {.use_jumps = false});
        if (query.find("&&") == std::string::npos || query.find_first_of("!|\"/") != std::string::npos ||
            query.find("«") != std::string::npos || query.find("»") != std::string::npos ||
            parsed.positive_terms.size() < 2) {
            throw std::invalid_argument("Jump pools require positive conjunctions of at least two terms");
        }
        for (const auto& word : parsed.positive_terms) {
            const auto df = mode == boolsearch::MatchMode::kExact ? index.Lookup(word).size()
                                                                  : search.forms(mode).Lookup(word).size();
            if (df < minimum_df) {
                throw std::invalid_argument("Jump pool term is not high-frequency: " + word);
            }
        }
        answers.push_back(parsed.documents);
    }
    return answers;
}

JumpBenchmark::PoolResult JumpBenchmark::Measure(const boolsearch::BooleanSearch& search,
                                                 const std::vector<std::string>& queries, const Answers& expected,
                                                 const JumpBenchmarkOptions& options,
                                                 boolsearch::SearchOptions execution) {
    PoolResult result;
    for (std::size_t q = 0; q < queries.size(); ++q) {
        QueryResult row;
        row.query = queries[q];
        row.hits = expected[q].size();
        execution.counters = &row.counters;
        if (search.Search(row.query, options.mode, execution) != expected[q]) {
            throw std::runtime_error("Jumps changed the complete search results");
        }
        execution.counters = nullptr;

        for (std::uint32_t repetition = 0; repetition < options.repetitions; ++repetition) {
            std::uint64_t count = 0;
            const auto start = Clock::now();
            for (std::uint32_t batch = 0; batch < options.batch_size; ++batch) {
                count += search.Search(row.query, options.mode, execution).size();
            }
            row.mean_ms += std::chrono::duration<double, std::milli>(Clock::now() - start).count();
            if (count != row.hits * static_cast<std::uint64_t>(options.batch_size)) {
                throw std::runtime_error("Jump benchmark result count changed");
            }
        }
        row.mean_ms /= static_cast<double>(options.repetitions) * options.batch_size;
        result.mean_ms += row.mean_ms;
        result.queries.push_back(std::move(row));
    }
    result.mean_ms /= queries.size();
    return result;
}

void JumpBenchmarkOptions::Validate() const {
    if (repetitions == 0 || repetitions > 100 || batch_size == 0 || batch_size > 100 || strides.empty() ||
        strides.size() > 16) {
        throw std::invalid_argument("Jump benchmark requires 1..100 repetitions/batch and 1..16 strides");
    }
    for (std::size_t i = 0; i < strides.size(); ++i) {
        if (strides[i] == 0 || strides[i] > 4096) {
            throw std::invalid_argument("Jump strides must be between 1 and 4096");
        }
        for (std::size_t j = 0; j < i; ++j) {
            if (strides[i] == strides[j]) {
                throw std::invalid_argument("Duplicate jump stride");
            }
        }
    }
}

void JumpBenchmark::Pools::Validate() const {
    if (training.empty() || test.empty() || training.size() > 64 || test.size() > 64) {
        throw std::invalid_argument("Each jump pool requires 1 to 64 queries");
    }
    for (const auto* pool : {&training, &test}) {
        for (std::size_t i = 0; i < pool->size(); ++i) {
            if (pool->at(i).empty() || pool->at(i).size() > 65536) {
                throw std::invalid_argument("Invalid jump query length");
            }
            for (std::size_t j = 0; j < i; ++j) {
                if (pool->at(i) == pool->at(j)) {
                    throw std::invalid_argument("Duplicate query within jump pool");
                }
            }
        }
    }
    for (const auto& train : training) {
        for (const auto& held_out : test) {
            if (train == held_out) {
                throw std::invalid_argument("Training and test jump pools overlap");
            }
        }
    }
}

}  // namespace analysis
