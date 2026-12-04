#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

#include "boolean_search/query.hpp"
#include "index_format.hpp"
#include "index_loader.hpp"
#include "index_saver.hpp"
#include "indexer.hpp"
#include "jump_benchmark.hpp"
#include "posting_intersection.hpp"
#include "ranked_search.hpp"
#include "skip_table.hpp"
#include "test_files.hpp"

namespace {
using boolsearch::MatchMode;
using indexing::DocList;
using indexing::detail::IndexFormat;

class PhraseTest : public ::testing::Test {
   protected:
    indexing::Index Build() {
        return indexing::Indexer{}.Build(files_
                                             .Write("phrases.tsv",
                                                    "Что где когда\tu0\tдрузь хрустальная сова\n"
                                                    "Игра\tu1\tчто мы где же когда квн\n"
                                                    "Порядок\tu2\tкогда где что друзья\n"
                                                    "Далеко\tu3\tчто раз два где три четыре когда\n"
                                                    "Сова\tu4\tчто где когда хрустальную сову\n"
                                                    "Повторы\tu5\tда да нет да\n"
                                                    "Конец что\tu6\tгде когда\n")
                                             .string());
    }
    search_test::TestFiles files_;
};

TEST_F(PhraseTest, SupportsBothQuotesExactOrderAndInclusiveEndpointDistance) {
    const auto index = Build();
    const boolsearch::BooleanSearch search(index);
    EXPECT_EQ(search.Search("\"что где когда\"", MatchMode::kExact), (DocList{0, 4, 6}));
    EXPECT_EQ(search.Search("«что где когда»", MatchMode::kExact), (DocList{0, 4, 6}));
    EXPECT_EQ(search.Search("«что где когда» / 5", MatchMode::kExact), (DocList{0, 1, 4, 6}));
    EXPECT_EQ(search.Search("«что где когда»/3", MatchMode::kExact), (DocList{0, 4, 6}));
    EXPECT_EQ(search.Search("«что где когда» /6", MatchMode::kExact), (DocList{0, 1, 3, 4, 6}));
    EXPECT_TRUE(search.Search("«что где когда»/1").empty());
    EXPECT_EQ(search.Search("«  ЧТО\tГДЕ\nКОГДА »\xc2\xa0/\xe2\x80\x83"
                            "5",
                            MatchMode::kExact),
              (DocList{0, 1, 4, 6}));
}

TEST_F(PhraseTest, CombinesPhrasesWithBooleanOperatorsAndNegation) {
    const auto index = Build();
    const boolsearch::BooleanSearch search(index);
    EXPECT_EQ(search.Search("«что где когда» && друзь"), (DocList{0}));
    EXPECT_EQ(search.Search("«что где когда» || квн", MatchMode::kExact), (DocList{0, 1, 4, 6}));
    EXPECT_EQ(search.Search("«что где когда» && !«хрустальная сова»", MatchMode::kExact), (DocList{4, 6}));
    EXPECT_EQ(search.Search("«что где когда» && !«хрустальная сова»"), (DocList{6}));
    EXPECT_EQ(search.Search("!(«что где когда» || !квн)", MatchMode::kExact), (DocList{1}));
    EXPECT_EQ(search.Evaluate("!(!«что где когда» || квн)", MatchMode::kExact, true).positive_terms,
              (std::vector<std::string>{"что", "где", "когда"}));
}

TEST_F(PhraseTest, RepeatedWordsRequireDistinctOccurrencesAndPreserveStemmingPositions) {
    const auto index = Build();
    const boolsearch::BooleanSearch search(index);
    EXPECT_EQ(search.Search("\"да да\""), (DocList{5}));
    EXPECT_TRUE(search.Search("\"да да да\"").empty());
    EXPECT_EQ(search.Search("\"да да да\"/3"), (DocList{5}));
    EXPECT_TRUE(search.Search("\"да да да\"/2").empty());
    EXPECT_EQ(search.Search("«хрустальная сова»"), (DocList{0, 4}));
    EXPECT_EQ(search.Search("«хрустальная сова»", MatchMode::kExact), (DocList{0}));
    EXPECT_EQ(search.Search("«да»/0"), (DocList{5}));
    EXPECT_TRUE(search.Search("«несуществующий термин»").empty());
}

TEST_F(PhraseTest, QuotedQueriesRemainStrictUnderTfIdfAndDocumentCoordinatesIncludeTitle) {
    const auto index = Build();
    const boolsearch::BooleanSearch boolean(index);
    const ranking::RankedSearch ranked(index, boolean);
    const auto phrase = ranked.Search("«что где когда»", MatchMode::kExact);
    EXPECT_TRUE(phrase.ranked);
    EXPECT_TRUE(phrase.strict);
    EXPECT_EQ(phrase.hits.size(), 3);
    // Doc 6 deliberately spans the title/body boundary in the defined document token sequence.
    EXPECT_EQ(boolean.Search("«конец что где когда»", MatchMode::kExact), (DocList{6}));
    EXPECT_EQ(ranked.Search("что где когда", MatchMode::kExact).hits.size(), 6);
}

TEST_F(PhraseTest, RejectsMalformedQuotesDistancesLimitsAndUnavailablePositions) {
    const auto index = Build();
    const boolsearch::BooleanSearch search(index);
    for (const auto* query : {"\"что", "«что", "что»", "\"\"", "«»", "«...!»", "\"что\"/", "\"что\"/-1", "\"что\"/1.5",
                              "\"что\"/4294967296", "/5", "«что»/2/3", "«что» &&"}) {
        SCOPED_TRACE(query);
        EXPECT_THROW(search.Search(query), std::runtime_error);
    }
    std::string huge = "\"";
    for (int i = 0; i < 65; ++i) {
        huge += "a ";
    }
    huge += '"';
    EXPECT_THROW(search.Search(huge), std::runtime_error);
    const indexing::Index legacy(index.documents(), index.terms(), index.statistics(), index.frequencies());
    const boolsearch::BooleanSearch old(legacy);
    EXPECT_THROW(old.Search("«что где когда»"), std::runtime_error);
    EXPECT_FALSE(old.Search("что && где").empty());
}

class PhraseOracleTest : public ::testing::Test {
   protected:
    static bool Enumerate(const std::vector<std::string>& text, const std::vector<std::string>& phrase, std::size_t word,
                          std::size_t previous, std::size_t first, int span) {
        if (word == phrase.size()) {
            return true;
        }
        for (std::size_t position = word == 0 ? 0 : previous + 1; position < text.size(); ++position) {
            if (text[position] != phrase[word]) {
                continue;
            }
            if (word != 0 && ((span < 0 && position != previous + 1) ||
                              (span >= 0 && position - first > static_cast<std::size_t>(span)))) {
                continue;
            }
            if (Enumerate(text, phrase, word + 1, position, word == 0 ? position : first, span)) {
                return true;
            }
        }
        return false;
    }
    search_test::TestFiles files_;
};

TEST_F(PhraseOracleTest, ExhaustiveShortDocumentsMatchIndependentOrderedSubsequenceOracle) {
    std::vector<std::vector<std::string>> documents;
    std::string corpus;
    std::size_t combinations = 1;
    for (std::size_t length = 0; length <= 5; ++length) {
        for (std::size_t value = 0; value < combinations; ++value) {
            auto digits = value;
            std::vector<std::string> words;
            corpus += "!\tu/" + std::to_string(documents.size()) + "\t";
            for (std::size_t i = 0; i < length; ++i) {
                words.emplace_back(1, static_cast<char>('a' + digits % 3));
                corpus += words.back() + " ";
                digits /= 3;
            }
            corpus += '\n';
            documents.push_back(words);
        }
        combinations *= 3;
    }
    const auto index = indexing::Indexer{}.Build(files_.Write("oracle.tsv", corpus).string());
    const boolsearch::BooleanSearch search(index);
    for (std::size_t length = 1, count = 3; length <= 3; ++length, count *= 3) {
        for (std::size_t value = 0; value < count; ++value) {
            auto digits = value;
            std::vector<std::string> words;
            std::string query = "\"";
            for (std::size_t i = 0; i < length; ++i) {
                words.emplace_back(1, static_cast<char>('a' + digits % 3));
                query += words.back() + " ";
                digits /= 3;
            }
            query += '"';
            for (const auto span : {-1, 0, 1, 2, 3, 4}) {
                DocList expected;
                for (std::size_t doc = 0; doc < documents.size(); ++doc) {
                    if (Enumerate(documents[doc], words, 0, 0, 0, span)) {
                        expected.push_back(doc);
                    }
                }
                const auto request = query + (span < 0 ? "" : "/" + std::to_string(span));
                SCOPED_TRACE(request);
                EXPECT_EQ(search.Search(request, MatchMode::kExact), expected);
                EXPECT_EQ(search.Search(request, MatchMode::kExact, {.use_jumps = false}), expected);
            }
        }
    }
}

TEST(SkipTableTest, SkipsNeverChangeIntersectionsAcrossStridesAndSkew) {
    std::uint32_t state = 37;
    for (int sample = 0; sample < 25; ++sample) {
        DocList left, right, expected;
        for (std::uint32_t doc = 0; doc < 800; ++doc) {
            state = state * 1664525u + 1013904223u;
            const bool a = state % 7 < 4;
            const bool b = (state >> 8) % 17 < 3;
            if (a) {
                left.push_back(doc);
            }
            if (b) {
                right.push_back(doc);
            }
            if (a && b) {
                expected.push_back(doc);
            }
        }
        for (const auto stride : {1u, 2u, 3u, 8u, 16u, 64u, 1024u}) {
            const skipping::SkipTable a(left, {}, stride), b(right, {}, stride);
            EXPECT_EQ(skipping::PostingIntersection{}.Run({&left, nullptr, nullptr, &a}, {&right, nullptr, nullptr, &b}),
                      expected);
        }
    }
}

TEST(SkipTableTest, UsesCheckpointsIncludingEqualTargetsAndTracksAvoidedPostings) {
    DocList dense;
    for (std::uint32_t i = 0; i < 10000; ++i) {
        dense.push_back(i);
    }
    const DocList sparse = {10, 9990, 9999};
    const skipping::SkipTable table(dense, {}, 10);
    skipping::Counters jumps, linear;
    const skipping::PostingView a{&dense, nullptr, nullptr, &table}, b{&sparse};
    EXPECT_EQ(skipping::PostingIntersection{}.Run(a, b, true, &jumps), sparse);
    EXPECT_EQ(skipping::PostingIntersection{}.Run(a, b, false, &linear), sparse);
    EXPECT_GT(jumps.jumps, 0);
    EXPECT_GT(jumps.skipped_postings, 9000);
    EXPECT_LT(jumps.document_comparisons, linear.document_comparisons);
    EXPECT_EQ(linear.jumps, 0);
}

TEST(SkipTableTest, OwnsBinaryRecordsValidatesCheckpointsAndRestoresPositionOffsets) {
    std::ostringstream out(std::ios::binary);
    out << skipping::SkipPoint{9, 4};
    EXPECT_EQ(out.str(), std::string("\x09\0\0\0\x04\0\0\0", 8));
    std::istringstream input(out.str(), std::ios::binary);
    skipping::SkipPoint point;
    input >> point;
    EXPECT_EQ(point, (skipping::SkipPoint{9, 4}));
    const DocList documents = {1, 3, 5, 7, 9};
    const std::vector<std::uint32_t> tf = {2, 1, 3, 1, 4};
    const skipping::SkipTable table(documents, tf, 2);
    EXPECT_EQ(table.PositionOffset(tf, 4), 7);
    EXPECT_EQ(table.PositionOffset(tf, 3), 6);
    EXPECT_THROW((skipping::SkipTable(documents, tf, 2, {{5, 1}, {9, 4}})), std::runtime_error);
    EXPECT_THROW((skipping::SkipTable(documents, tf, 0)), std::invalid_argument);
    std::istringstream truncated(std::string(7, '\0'));
    EXPECT_THROW(truncated >> point, std::runtime_error);
}

TEST_F(PhraseTest, SavesAndLoadsCheckpointsAndContinuesReadingVersion20) {
    const auto index = Build();
    for (const auto stride : {0u, 1u, 3u, 64u}) {
        const auto path = files_.Path("jumps.bin").string();
        indexing::IndexSaver{}.Save(index, path, 1, compression::Encoding::kVariableByte, stride);
        const auto loaded = indexing::IndexLoader{}.Load(path);
        EXPECT_EQ(loaded.skips().has_value(), stride != 0);
        if (stride != 0) {
            EXPECT_EQ(loaded.skips()->stride, stride);
        }
        const boolsearch::BooleanSearch search(loaded);
        EXPECT_EQ(search.Search("«что где когда»/5", MatchMode::kExact), (DocList{0, 1, 4, 6}));
        EXPECT_EQ(loaded.statistics().position_count, index.statistics().token_count);
        EXPECT_EQ(loaded.statistics().posting_count, index.statistics().posting_count);
    }
}

TEST_F(PhraseTest, RejectsCorruptJumpHeadersAndCheckpointDestinations) {
    indexing::IndexSaver{}.Save(Build(), files_.Path("jumps.bin").string(), 1, compression::Encoding::kVariableByte, 1);
    const auto original = files_.Read("jumps.bin");
    std::istringstream input(original, std::ios::binary);
    IndexFormat::Header header;
    input >> header;
    IndexFormat::Section skips;
    for (std::uint32_t i = 0; i < header.section_count; ++i) {
        IndexFormat::Section section;
        input >> section;
        if (section.type == 7) {
            skips = section;
        }
    }
    ASSERT_GT(skips.count, 0);
    for (const auto offset : {skips.offset, skips.offset + 4, skips.offset + 8, skips.offset + 16, skips.offset + 20}) {
        auto bad = original;
        bad.at(offset) = offset < skips.offset + 8 ? 0 : static_cast<char>(0xff);
        files_.Write("bad.bin", bad);
        EXPECT_THROW(indexing::IndexLoader{}.Load(files_.Path("bad.bin").string()), std::runtime_error);
    }
}

TEST_F(PhraseTest, SelectsStrideFromTrainingAndRejectsOverlappingOrInvalidPools) {
    const auto index = Build();
    const boolsearch::BooleanSearch search(index);
    const analysis::JumpBenchmark::Pools pools{{"что && где"}, {"что && когда"}};
    analysis::JumpBenchmarkOptions options;
    options.strides = {1, 2, 4};
    options.repetitions = 2;
    options.batch_size = 2;
    const auto report = analysis::JumpBenchmark{}.Run(index, search, pools, options);
    ASSERT_EQ(report.candidates.size(), 3);
    double best = report.candidates[0].training.mean_ms;
    auto selected = report.candidates[0].stride;
    for (const auto& candidate : report.candidates) {
        if (candidate.training.mean_ms < best) {
            best = candidate.training.mean_ms;
            selected = candidate.stride;
        }
        EXPECT_EQ(candidate.training.queries[0].hits, report.training_baseline.queries[0].hits);
    }
    EXPECT_EQ(report.selected_stride, selected);
    EXPECT_EQ(report.test_baseline.queries[0].hits, report.test_selected.queries[0].hits);
    EXPECT_THROW((analysis::JumpBenchmark::Pools{{"a && b"}, {"a && b"}}.Validate()), std::invalid_argument);
    options.strides = {1, 1};
    EXPECT_THROW(options.Validate(), std::invalid_argument);
    options.strides = {0};
    EXPECT_THROW(options.Validate(), std::invalid_argument);
    options.strides = {1};
    options.repetitions = 0;
    EXPECT_THROW(options.Validate(), std::invalid_argument);
}

}  // namespace
