#include "compression_benchmark.hpp"

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <vector>

#include "index_format.hpp"

namespace analysis {
using Clock = std::chrono::steady_clock;
using compression::Encoding;
using indexing::detail::IndexFormat;

CompressionBenchmark::Report CompressionBenchmark::Run(const indexing::Index& index, std::uint32_t repetitions) const {
    if (!index.has_coordinates()) {
        throw std::invalid_argument("Rebuild as BIDX 2.0 to benchmark positional compression");
    }
    if (repetitions == 0 || repetitions > 20) {
        throw std::invalid_argument("Compression repetitions must be between 1 and 20");
    }
    index.ValidateCoordinates();
    Report report;
    report.medium_max_df = index.documents().size() / 100;
    if (report.medium_max_df < report.rare_max_df) {
        report.medium_max_df = report.rare_max_df;
    }
    MeasureParts(index, report);

    const auto start = Clock::now();
    const auto raw = Encode(index, Encoding::kRaw32);
    const auto encoded_raw = Clock::now();
    const auto compressed = Encode(index, Encoding::kVariableByte);
    report.raw_encode_ms = std::chrono::duration<double, std::milli>(encoded_raw - start).count();
    report.compressed_encode_ms = std::chrono::duration<double, std::milli>(Clock::now() - encoded_raw).count();

    Verify(index, raw, Encoding::kRaw32);
    Verify(index, compressed, Encoding::kVariableByte);
    report.verified_terms = index.terms().size();

    const char* names[] = {"all", "rare", "medium", "frequent"};
    for (std::size_t group = 0; group < 4; ++group) {
        Group result;
        result.name = names[group];
        for (std::size_t i = 0; i < index.terms().size(); ++i) {
            const auto& term = index.terms()[i];
            if (InGroup(term.postings.size(), group, report.medium_max_df)) {
                ++result.terms;
                result.postings += term.postings.size();
                result.positions += term.coordinates.positions.size();
                result.raw_bytes += raw[i].size() + IndexFormat::CoordinateRecord::kPrefixSize;
                result.compressed_bytes += compressed[i].size() + IndexFormat::CoordinateRecord::kPrefixSize;
            }
        }

        const auto expected = Scan(index, raw, Encoding::kRaw32, group, report.medium_max_df);
        if (Scan(index, compressed, Encoding::kVariableByte, group, report.medium_max_df) != expected) {
            throw std::runtime_error("Compressed traversal differs from raw traversal");
        }
        result.checksum = expected.checksum;
        result.raw_scan_ms = Measure(index, raw, Encoding::kRaw32, group, report.medium_max_df, repetitions, expected);
        result.compressed_scan_ms =
            Measure(index, compressed, Encoding::kVariableByte, group, report.medium_max_df, repetitions, expected);
        report.groups.push_back(result);
    }

    const auto fixed =
        report.header_directory_bytes + report.document_bytes + report.dictionary_bytes + report.statistics_bytes;
    report.raw_index_bytes = fixed + report.groups[0].raw_bytes;
    report.compressed_index_bytes = fixed + report.groups[0].compressed_bytes;
    return report;
}

CompressionBenchmark::Blocks CompressionBenchmark::Encode(const indexing::Index& index, Encoding encoding) {
    Blocks blocks;
    blocks.reserve(index.terms().size());
    for (const auto& term : index.terms()) {
        blocks.push_back(compression::PostingCodec{}.Encode(term.postings, term.coordinates, encoding));
    }
    return blocks;
}

void CompressionBenchmark::Verify(const indexing::Index& index, const Blocks& blocks, Encoding encoding) {
    for (std::size_t i = 0; i < index.terms().size(); ++i) {
        const auto& term = index.terms()[i];
        const auto decoded =
            compression::PostingCodec{}.Decode(blocks[i], encoding, index.documents().size(), term.postings.size());
        if (decoded.documents != term.postings || decoded.coordinates != term.coordinates) {
            throw std::runtime_error("Coordinate round trip changed documents, frequencies or positions");
        }
    }
}

bool CompressionBenchmark::InGroup(std::size_t df, std::size_t group, std::size_t medium_max) {
    switch (group) {
        case 0:
            return true;
        case 1:
            return df <= 10;
        case 2:
            return df > 10 && df <= medium_max;
        case 3:
            return df > medium_max;
    }
    return false;
}

compression::ScanResult CompressionBenchmark::Scan(const indexing::Index& index, const Blocks& blocks, Encoding encoding,
                                                   std::size_t group, std::size_t medium_max) {
    compression::ScanResult total;
    for (std::size_t i = 0; i < index.terms().size(); ++i) {
        const auto df = index.terms()[i].postings.size();
        if (InGroup(df, group, medium_max)) {
            const auto scanned = compression::PostingCodec{}.Scan(blocks[i], encoding, index.documents().size(), df);
            total.postings += scanned.postings;
            total.positions += scanned.positions;
            total.checksum += scanned.checksum;
        }
    }
    return total;
}

double CompressionBenchmark::Measure(const indexing::Index& index, const Blocks& blocks, Encoding encoding,
                                     std::size_t group, std::size_t medium_max, std::uint32_t repetitions,
                                     const compression::ScanResult& expected) {
    double milliseconds = 0;
    for (std::uint32_t i = 0; i < repetitions; ++i) {
        const auto start = Clock::now();
        const auto scanned = Scan(index, blocks, encoding, group, medium_max);
        milliseconds += std::chrono::duration<double, std::milli>(Clock::now() - start).count();
        if (scanned != expected) {
            throw std::runtime_error("Coordinate traversal counters changed");
        }
    }
    return milliseconds / repetitions;
}

void CompressionBenchmark::MeasureParts(const indexing::Index& index, Report& report) {
    const auto sections =
        4u + index.statistics().indexing.has_value() + index.frequencies().has_value() + index.skips().has_value();
    report.header_directory_bytes = IndexFormat::Header::kSize + sections * IndexFormat::Section::kSize;
    for (const auto& document : index.documents()) {
        report.document_bytes += IndexFormat::DocumentRecord::SizeOf(document.title, document.url);
    }
    for (const auto& term : index.terms()) {
        report.dictionary_bytes += IndexFormat::TermRecord::SizeOf(term.text);
    }
    report.statistics_bytes = IndexFormat::StatisticsRecord::kSize +
                              (index.statistics().indexing ? IndexFormat::IndexingRecord::kSize : 0) +
                              (index.frequencies() ? index.terms().size() * IndexFormat::FrequencyRecord::kSize : 0);
    if (index.skips()) {
        report.statistics_bytes += index.skips()->ByteSize();
    }
}

}  // namespace analysis
