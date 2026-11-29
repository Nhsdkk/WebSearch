#ifndef WEBSEARCH_SEARCH_ANALYSIS_INCLUDE_COMPRESSION_BENCHMARK_HPP_
#define WEBSEARCH_SEARCH_ANALYSIS_INCLUDE_COMPRESSION_BENCHMARK_HPP_

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "index.hpp"

namespace analysis {

class CompressionBenchmark {
   public:
    struct Group {
        std::string name;
        std::uint64_t terms = 0;
        std::uint64_t postings = 0;
        std::uint64_t positions = 0;
        std::uint64_t raw_bytes = 0;
        std::uint64_t compressed_bytes = 0;
        double raw_scan_ms = 0;
        double compressed_scan_ms = 0;
        std::uint64_t checksum = 0;
    };

    struct Report {
        std::size_t rare_max_df = 10;
        std::size_t medium_max_df = 10;
        std::uint64_t header_directory_bytes = 0;
        std::uint64_t document_bytes = 0;
        std::uint64_t dictionary_bytes = 0;
        std::uint64_t statistics_bytes = 0;
        std::uint64_t raw_index_bytes = 0;
        std::uint64_t compressed_index_bytes = 0;
        double raw_encode_ms = 0;
        double compressed_encode_ms = 0;
        std::uint64_t verified_terms = 0;
        std::vector<Group> groups;
    };

    Report Run(const indexing::Index& index, std::uint32_t repetitions = 3) const;

   private:
    using Blocks = std::vector<std::vector<std::uint8_t>>;
    static Blocks Encode(const indexing::Index& index, compression::Encoding encoding);
    static void Verify(const indexing::Index& index, const Blocks& blocks, compression::Encoding encoding);
    static bool InGroup(std::size_t df, std::size_t group, std::size_t medium_max);
    static compression::ScanResult Scan(const indexing::Index& index, const Blocks& blocks,
                                        compression::Encoding encoding, std::size_t group, std::size_t medium_max);
    static double Measure(const indexing::Index& index, const Blocks& blocks, compression::Encoding encoding,
                          std::size_t group, std::size_t medium_max, std::uint32_t repetitions,
                          const compression::ScanResult& expected);
    static void MeasureParts(const indexing::Index& index, Report& report);
};

}  // namespace analysis
#endif  // WEBSEARCH_SEARCH_ANALYSIS_INCLUDE_COMPRESSION_BENCHMARK_HPP_
