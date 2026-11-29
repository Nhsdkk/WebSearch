#include <gtest/gtest.h>

#include <cmath>
#include <cstdint>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

#include "boolean_search/query.hpp"
#include "compression_benchmark.hpp"
#include "index_format.hpp"
#include "index_loader.hpp"
#include "index_saver.hpp"
#include "indexer.hpp"
#include "posting_codec.hpp"
#include "ranked_search.hpp"
#include "test_files.hpp"

namespace {
using compression::Encoding;
using compression::PostingCodec;
using indexing::detail::IndexFormat;

TEST(PostingCodecTest, HasDocumentedBitLayoutAndCanonicalBoundaries) {
    const compression::PostingBlock block{{0, 128}, {{2, 1}, {0, 128, 127}}};
    const auto bytes = PostingCodec{}.Encode(block.documents, block.coordinates, Encoding::kVariableByte);
    EXPECT_EQ(bytes, (std::vector<std::uint8_t>{1, 2, 1, 0x80, 1, 0x80, 1, 1, 0x80, 1}));
    EXPECT_EQ(PostingCodec{}.Decode(bytes, Encoding::kVariableByte, 129, 2), block);
    EXPECT_EQ(PostingCodec{}.Scan(bytes, Encoding::kVariableByte, 129, 2), (compression::ScanResult{2, 3, 386}));

    const compression::PostingBlock maximum{{UINT32_MAX - 1}, {{1}, {UINT32_MAX - 1}}};
    for (const auto encoding : {Encoding::kRaw32, Encoding::kVariableByte}) {
        const auto encoded = PostingCodec{}.Encode(maximum.documents, maximum.coordinates, encoding);
        EXPECT_EQ(PostingCodec{}.Decode(encoded, encoding, UINT32_MAX, 1), maximum);
        EXPECT_EQ(PostingCodec{}.Decode({}, encoding, 0, 0), compression::PostingBlock{});
    }
}

TEST(PostingCodecTest, RejectsTruncationOverflowOverlongIntegersAndInvalidCoordinates) {
    const std::vector<std::vector<std::uint8_t>> malformed = {
        {0, 1, 1},       {1, 0, 1},    {1, 1, 0},
        {0x81, 0, 1, 1}, {1, 1, 0x80}, {0xff, 0xff, 0xff, 0xff, 0x10, 1, 1},
        {1, 1, 1, 0},    {1, 2, 1, 0}, {0xff, 0xff, 0xff, 0xff, 0x8f, 1, 1}};
    for (const auto& bytes : malformed) {
        EXPECT_THROW(PostingCodec{}.Decode(bytes, Encoding::kVariableByte, UINT32_MAX, 1), std::runtime_error);
    }
    EXPECT_THROW(PostingCodec{}.Encode({0, 0}, {{1, 1}, {0, 0}}, Encoding::kRaw32), std::runtime_error);
    EXPECT_THROW(PostingCodec{}.Encode({0}, {{2}, {1, 1}}, Encoding::kVariableByte), std::runtime_error);
    EXPECT_THROW(PostingCodec{}.Decode({1, 0, 0}, Encoding::kRaw32, 1, 1), std::runtime_error);
    EXPECT_THROW(PostingCodec::Parse("gzip"), std::invalid_argument);
}

TEST(PostingCodecTest, RoundTripsDeterministicGeneratedPostingLists) {
    std::uint32_t random = 19;
    for (std::uint32_t sample = 0; sample < 120; ++sample) {
        compression::PostingBlock block;
        std::uint32_t document = 0;
        for (std::uint32_t i = 0; i < sample; ++i) {
            random = random * 1664525u + 1013904223u;
            document += 1 + random % 10000;
            block.documents.push_back(document);
            const auto frequency = 1 + random % 8;
            block.coordinates.frequencies.push_back(frequency);
            std::uint32_t position = 0;
            for (std::uint32_t j = 0; j < frequency; ++j) {
                random = random * 1664525u + 1013904223u;
                position += 1 + random % 40000;
                block.coordinates.positions.push_back(position);
            }
        }
        const auto raw = PostingCodec{}.Encode(block.documents, block.coordinates, Encoding::kRaw32);
        const auto compressed = PostingCodec{}.Encode(block.documents, block.coordinates, Encoding::kVariableByte);
        EXPECT_EQ(PostingCodec{}.Decode(raw, Encoding::kRaw32, document + 1, sample), block);
        EXPECT_EQ(PostingCodec{}.Decode(compressed, Encoding::kVariableByte, document + 1, sample), block);
        EXPECT_EQ(PostingCodec{}.Scan(raw, Encoding::kRaw32, document + 1, sample),
                  PostingCodec{}.Scan(compressed, Encoding::kVariableByte, document + 1, sample));
    }
}

class PositionalIndexTest : public ::testing::Test {
   protected:
    indexing::Index Build() {
        return indexing::Indexer{}.Build(
            files_.Write("corpus.tsv", "a\tu0\ta b\na\tu1\tc\nb\tu2\tc c\n!\tu3\t\n").string());
    }
    search_test::TestFiles files_;
};

TEST_F(PositionalIndexTest, RetainsTitleAndBodyPositionsAndRoundTripsBothEncodings) {
    const auto index = Build();
    ASSERT_TRUE(index.has_coordinates());
    ASSERT_EQ(index.terms().size(), 3);
    EXPECT_EQ(index.terms()[0].coordinates, (compression::Coordinates{{2, 1}, {0, 1, 0}}));
    EXPECT_EQ(index.terms()[1].coordinates, (compression::Coordinates{{1, 1}, {2, 0}}));
    EXPECT_EQ(index.terms()[2].coordinates, (compression::Coordinates{{1, 2}, {1, 1, 2}}));

    for (const auto encoding : {Encoding::kRaw32, Encoding::kVariableByte}) {
        const auto path = files_.Path(PostingCodec::Name(encoding)).string();
        indexing::IndexSaver{}.Save(index, path, 1, encoding);
        const auto loaded = indexing::IndexLoader{}.Load(path);
        EXPECT_TRUE(loaded.has_coordinates());
        EXPECT_EQ(loaded.encoding(), encoding);
        EXPECT_EQ(loaded.frequencies(), index.frequencies());
        for (std::size_t i = 0; i < index.terms().size(); ++i) {
            EXPECT_EQ(loaded.terms()[i].postings, index.terms()[i].postings);
            EXPECT_EQ(loaded.terms()[i].coordinates, index.terms()[i].coordinates);
        }
    }
}

TEST_F(PositionalIndexTest, RejectsInvalidBlockLengthsPayloadsAndCounters) {
    const auto path = files_.Path("index.bin").string();
    indexing::IndexSaver{}.Save(Build(), path);
    const auto original = files_.Read("index.bin");
    std::istringstream input(original, std::ios::binary);
    IndexFormat::Header header;
    input >> header;
    IndexFormat::Section postings;
    for (std::uint32_t i = 0; i < header.section_count; ++i) {
        IndexFormat::Section section;
        input >> section;
        if (section.type == 3) {
            postings = section;
        }
    }
    for (const auto offset : {postings.offset, postings.offset + 8, postings.offset + 9}) {
        auto bad = original;
        bad[static_cast<std::size_t>(offset)] = offset == postings.offset ? static_cast<char>(0xff) : 0;
        files_.Write("bad.bin", bad);
        EXPECT_THROW(indexing::IndexLoader{}.Load(files_.Path("bad.bin").string()), std::runtime_error);
    }
    std::istringstream truncated(std::string(7, '\0'));
    IndexFormat::CoordinateRecord record;
    EXPECT_THROW(truncated >> record, std::runtime_error);
}

TEST_F(PositionalIndexTest, CompressionBenchmarkCountsSameDataAndRejectsLegacyIndexes) {
    const auto index = Build();
    const auto report = analysis::CompressionBenchmark{}.Run(index, 1);
    ASSERT_EQ(report.groups.size(), 4);
    EXPECT_EQ(report.groups[0].terms, 3);
    EXPECT_EQ(report.verified_terms, 3);
    EXPECT_EQ(report.groups[0].postings, 6);
    EXPECT_EQ(report.groups[0].positions, 8);
    EXPECT_EQ(report.groups[0].raw_bytes, 3 * 8 + 4 * (6 * 2 + 8));
    EXPECT_EQ(report.groups[0].compressed_bytes, 3 * 8 + 6 * 2 + 8);
    EXPECT_EQ(report.groups[1].raw_bytes, report.groups[0].raw_bytes);
    EXPECT_EQ(report.groups[2].terms, 0);
    EXPECT_EQ(report.groups[3].terms, 0);
    const indexing::Index legacy(index.documents(), index.terms(), index.statistics(), index.frequencies());
    EXPECT_THROW(analysis::CompressionBenchmark{}.Run(legacy), std::invalid_argument);
    EXPECT_THROW(analysis::CompressionBenchmark{}.Run(index, 0), std::invalid_argument);
    EXPECT_THROW(analysis::CompressionBenchmark{}.Run(index, 21), std::invalid_argument);
}

TEST_F(PositionalIndexTest, FrequencyGroupsHaveDisjointDocumentFrequencyBoundaries) {
    std::string corpus;
    for (int i = 0; i < 2000; ++i) {
        corpus += "!\tu/" + std::to_string(i) + "\t";
        if (i < 10) {
            corpus += "rare ";
        }
        if (i < 11) {
            corpus += "mediumone ";
        }
        if (i < 20) {
            corpus += "mediumtwo ";
        }
        if (i < 21) {
            corpus += "frequent ";
        }
        corpus += '\n';
    }
    const auto index = indexing::Indexer{}.Build(files_.Write("groups.tsv", corpus).string());
    const auto report = analysis::CompressionBenchmark{}.Run(index, 1);
    EXPECT_EQ(report.medium_max_df, 20);
    EXPECT_EQ(report.groups[1].terms, 1);
    EXPECT_EQ(report.groups[2].terms, 2);
    EXPECT_EQ(report.groups[3].terms, 1);
    EXPECT_EQ(report.groups[1].positions, 10);
    EXPECT_EQ(report.groups[2].positions, 31);
    EXPECT_EQ(report.groups[3].positions, 21);
    EXPECT_EQ(report.groups[0].raw_bytes,
              report.groups[1].raw_bytes + report.groups[2].raw_bytes + report.groups[3].raw_bytes);
}

TEST_F(PositionalIndexTest, EmptyPositionalIndexHasNoScoresOrTraversalPayload) {
    const auto index = indexing::Indexer{}.Build(files_.Write("empty.tsv", "").string());
    const boolsearch::BooleanSearch boolean(index);
    EXPECT_TRUE(ranking::RankedSearch(index, boolean).Search("!a").hits.empty());
    const auto report = analysis::CompressionBenchmark{}.Run(index, 1);
    EXPECT_EQ(report.groups[0].positions, 0);
    EXPECT_EQ(report.groups[0].raw_bytes, 0);
    EXPECT_EQ(report.groups[0].compressed_bytes, 0);
}

TEST_F(PositionalIndexTest, NewMajorVersionStillSkipsUnknownOptionalSections) {
    indexing::IndexSaver{}.Save(Build(), files_.Path("index.bin").string());
    const auto original = files_.Read("index.bin");
    std::istringstream input(original, std::ios::binary);
    IndexFormat::Header header;
    input >> header;
    std::vector<IndexFormat::Section> sections(header.section_count);
    for (auto& section : sections) {
        input >> section;
    }

    header.minor_version = 1;
    header.directory_offset = original.size();
    ++header.section_count;
    const auto extra_offset = original.size() + header.section_count * IndexFormat::Section::kSize;
    header.file_size = extra_offset + 1;
    sections.push_back({99, 0, extra_offset, 1, 1});

    std::ostringstream output(std::ios::binary);
    output << header;
    output.write(original.data() + header.kSize, original.size() - header.kSize);
    for (const auto& section : sections) {
        output << section;
    }
    output.put('x');
    files_.Write("future.bin", output.str());
    const auto loaded = indexing::IndexLoader{}.Load(files_.Path("future.bin").string());
    EXPECT_TRUE(loaded.has_coordinates());
    EXPECT_EQ(loaded.terms()[0].coordinates, Build().terms()[0].coordinates);
}

TEST_F(PositionalIndexTest, FuzzyQueriesUseUnionAndExplicitBooleanQueriesKeepStrictSemantics) {
    const auto index = Build();
    const boolsearch::BooleanSearch boolean(index);
    const ranking::RankedSearch search(index, boolean);
    const auto fuzzy = search.Search("a b", boolsearch::MatchMode::kExact);
    EXPECT_TRUE(fuzzy.ranked);
    EXPECT_FALSE(fuzzy.strict);
    ASSERT_EQ(fuzzy.hits.size(), 3);
    EXPECT_EQ(fuzzy.hits[0].document, 0);
    for (const auto& hit : fuzzy.hits) {
        EXPECT_TRUE(std::isfinite(hit.score));
        EXPECT_GE(hit.score, 0);
        EXPECT_LE(hit.score, 1 + 1e-12);
    }

    const auto strict = search.Search("a && b");
    EXPECT_TRUE(strict.strict);
    ASSERT_EQ(strict.hits.size(), 1);
    EXPECT_EQ(strict.hits[0].document, 0);
    EXPECT_EQ(boolean.Search("a b"), (indexing::DocList{0}));
    EXPECT_TRUE(search.Search("missing").hits.empty());
    EXPECT_TRUE(search.Search("").hits.empty());
    EXPECT_THROW(search.Search("a ||"), std::runtime_error);
}

TEST_F(PositionalIndexTest, IgnoresNegativeOperandsForScoringAndHandlesEmptyDocumentNorms) {
    const auto index = Build();
    const boolsearch::BooleanSearch boolean(index);
    const ranking::RankedSearch search(index, boolean);
    EXPECT_EQ(boolean.Evaluate("!(a || !b)", boolsearch::MatchMode::kExact, true).positive_terms,
              (std::vector<std::string>{"b"}));
    EXPECT_EQ(boolean.Evaluate("!!a", boolsearch::MatchMode::kExact, true).positive_terms,
              (std::vector<std::string>{"a"}));
    const auto negative = search.Search("!a");
    ASSERT_EQ(negative.hits.size(), 2);
    EXPECT_EQ(negative.hits[0].document, 2);
    EXPECT_EQ(negative.hits[1].document, 3);
    EXPECT_EQ(negative.hits[0].score, 0);
    EXPECT_EQ(negative.hits[1].score, 0);
}

TEST_F(PositionalIndexTest, UsesDocumentTfAndFullVectorCosineNormalization) {
    const auto index = Build();
    const boolsearch::BooleanSearch boolean(index);
    const auto result = ranking::RankedSearch(index, boolean).Search("a", boolsearch::MatchMode::kExact);
    ASSERT_EQ(result.hits.size(), 2);
    // All three terms have df=2, so the common IDF factor cancels in these cosines.
    const auto log_tf = 1 + std::log(2.0);
    EXPECT_EQ(result.hits[0].document, 0);
    EXPECT_NEAR(result.hits[0].score, log_tf / std::sqrt(log_tf * log_tf + 1), 1e-12);
    EXPECT_NEAR(result.hits[1].score, 1 / std::sqrt(2.0), 1e-12);
    EXPECT_NEAR(ranking::RankedSearch::Weight(2, 2, 4), (1 + std::log(2.0)) * (1 + std::log(5.0 / 3)), 1e-12);
    EXPECT_THROW(ranking::RankedSearch::Weight(1, 0, 4), std::invalid_argument);
}

TEST_F(PositionalIndexTest, LegacyFilesRetainBooleanBehaviorWithoutInventedTf) {
    const auto source = Build();
    const indexing::Index legacy(source.documents(), source.terms(), source.statistics(), source.frequencies());
    const boolsearch::BooleanSearch boolean(legacy);
    const auto result = ranking::RankedSearch(legacy, boolean).Search("a b");
    EXPECT_FALSE(result.ranked);
    EXPECT_TRUE(result.strict);
    ASSERT_EQ(result.hits.size(), 1);
    EXPECT_EQ(result.hits[0].document, 0);
}

TEST_F(PositionalIndexTest, SumsStemTfBeforeWeightingAndKeepsExactModeDistinct) {
    const auto index = indexing::Indexer{}.Build(files_.Write("ru.tsv", "кошка\tu0\tкошки\nкошка\tu1\t\n").string());
    const boolsearch::BooleanSearch boolean(index);
    const auto* family = boolean.stems().FindStem("кошк");
    ASSERT_NE(family, nullptr);
    EXPECT_EQ(family->frequencies, (std::vector<std::uint32_t>{2, 1}));
    const ranking::RankedSearch search(index, boolean);
    EXPECT_EQ(search.Search("кошками").hits.size(), 2);
    EXPECT_TRUE(search.Search("кошками", boolsearch::MatchMode::kExact).hits.empty());
    const auto duplicated = search.Search("кошка кошки");
    ASSERT_EQ(duplicated.hits.size(), 2);
    EXPECT_NEAR(duplicated.hits[0].score, 1, 1e-12);
    EXPECT_NEAR(duplicated.hits[1].score, 1, 1e-12);
}

}  // namespace
