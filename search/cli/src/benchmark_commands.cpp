#include <charconv>
#include <cstdint>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "boolean_search/query.hpp"
#include "command_line.hpp"
#include "compression_benchmark.hpp"
#include "index_loader.hpp"
#include "jump_benchmark.hpp"
#include "tokenization_benchmark.hpp"

namespace cli {
namespace {

class BenchmarkInput {
   public:
    static std::uint32_t Repetitions(int argc, char** argv, int required, std::uint32_t fallback) {
        if (argc == required) {
            return fallback;
        }
        if (argc != required + 2 || std::string_view(argv[required]) != "--repetitions") {
            throw std::invalid_argument("Expected input files followed by optional --repetitions N. See cli --help");
        }
        const std::string_view value(argv[required + 1]);
        std::uint32_t count = 0;
        const auto end = value.data() + value.size();
        const auto result = std::from_chars(value.data(), end, count);
        if (result.ec != std::errc{} || result.ptr != end || count == 0) {
            throw std::invalid_argument("Expected a positive repetition count");
        }
        return count;
    }

    static std::vector<std::string> Queries(const std::string& path) {
        std::ifstream input(path);
        if (!input) {
            throw std::runtime_error("Cannot open jump queries: " + path);
        }
        std::vector<std::string> queries;
        for (std::string line; std::getline(input, line);) {
            if (!line.empty() && line.back() == '\r') {
                line.pop_back();
            }
            if (!line.empty()) {
                queries.push_back(line);
            }
        }
        if (input.bad() || !input.eof()) {
            throw std::runtime_error("Cannot read jump queries: " + path);
        }
        return queries;
    }
};

}  // namespace

int CommandLine::Tokenize(int argc, char** argv) {
    using indexing::TokenizationBenchmark;
    const auto count = BenchmarkInput::Repetitions(argc, argv, 2, TokenizationBenchmark::kDefaultRepetitions);
    const auto report = TokenizationBenchmark{}.Run(argv[1], count);
    std::cout << "percentage\tdocuments\ttext_bytes\ttokens\tavg_chars\tavg_bytes\ttokenization_ms\ttotal_ms"
                 "\tms_per_kib\tkib_per_second\n"
              << std::setprecision(12);
    for (const auto& sample : report.samples) {
        std::cout << sample.percentage << '\t' << sample.documents << '\t' << sample.text_bytes << '\t' << sample.tokens
                  << '\t' << sample.AverageTokenCharacters() << '\t' << sample.AverageTokenBytes() << '\t'
                  << sample.MeanTokenizationMs() << '\t' << sample.MeanTotalMs() << '\t' << sample.MillisecondsPerKib()
                  << '\t' << sample.KibPerSecond() << '\n';
    }
    return 0;
}

int CommandLine::Compression(int argc, char** argv) {
    const auto count = BenchmarkInput::Repetitions(argc, argv, 2, 3);
    const auto index = indexing::IndexLoader{}.Load(argv[1]);
    const auto report = analysis::CompressionBenchmark{}.Run(index, count);
    std::cout << "group\tterms\tpostings\tpositions\traw_bytes\tvbyte_bytes\traw_scan_ms\tvbyte_scan_ms\n"
              << std::setprecision(12);
    for (const auto& group : report.groups) {
        std::cout << group.name << '\t' << group.terms << '\t' << group.postings << '\t' << group.positions << '\t'
                  << group.raw_bytes << '\t' << group.compressed_bytes << '\t' << group.raw_scan_ms << '\t'
                  << group.compressed_scan_ms << '\n';
    }
    std::cerr << "Verified terms: " << report.verified_terms << "\nRaw32 index: " << report.raw_index_bytes
              << " bytes, encoding " << report.raw_encode_ms << " ms\nVByte index: " << report.compressed_index_bytes
              << " bytes, encoding " << report.compressed_encode_ms << " ms\n";
    return 0;
}

int CommandLine::Jumps(int argc, char** argv) {
    analysis::JumpBenchmarkOptions options;
    options.repetitions = BenchmarkInput::Repetitions(argc, argv, 4, options.repetitions);
    const analysis::JumpBenchmark::Pools pools{BenchmarkInput::Queries(argv[2]), BenchmarkInput::Queries(argv[3])};
    const auto index = indexing::IndexLoader{}.Load(argv[1]);
    const boolsearch::BooleanSearch search(index);
    const auto report = analysis::JumpBenchmark{}.Run(index, search, pools, options);
    std::cout << "pool\tstride\tmean_ms\tspeedup\n"
              << std::setprecision(12) << "training\t0\t" << report.training_baseline.mean_ms << "\t1\n";
    for (const auto& candidate : report.candidates) {
        const double ms = candidate.training.mean_ms;
        std::cout << "training\t" << candidate.stride << '\t' << ms << '\t'
                  << (ms > 0 ? report.training_baseline.mean_ms / ms : 0) << '\n';
    }
    const double ms = report.test_selected.mean_ms;
    std::cout << "test\t0\t" << report.test_baseline.mean_ms << "\t1\n"
              << "test\t" << report.selected_stride << '\t' << ms << '\t'
              << (ms > 0 ? report.test_baseline.mean_ms / ms : 0) << '\n';
    return 0;
}

}  // namespace cli
