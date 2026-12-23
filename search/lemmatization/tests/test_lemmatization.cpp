#include <gtest/gtest.h>

#include <cmath>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

#include "boolean_search/query.hpp"
#include "indexer.hpp"
#include "lemma_dictionary.hpp"
#include "ranked_search.hpp"
#include "russian_lemmatizer.hpp"
#include "test_files.hpp"

namespace lemmatization {

TEST(RussianLemmatizerTest, ReturnsDictionaryHeadwordsForNounsVerbsAndAdjectives) {
    const RussianLemmatizer lemmatizer;
    for (const auto* form : {"машина", "машины", "машиной", "машинами"}) {
        EXPECT_EQ(lemmatizer.Lemmatize(form), "машина");
    }
    EXPECT_EQ(lemmatizer.Lemmatize("красными"), "красный");
    EXPECT_EQ(lemmatizer.Lemmatize("читали"), "читать");
}

TEST(RussianLemmatizerTest, UnifiesIrregularFormsWithoutSuffixHeuristics) {
    const RussianLemmatizer lemmatizer;
    EXPECT_EQ(lemmatizer.Lemmatize("людьми"), "человек");
    EXPECT_EQ(lemmatizer.Lemmatize("люди"), "человек");
    EXPECT_EQ(lemmatizer.Lemmatize("шёл"), "идти");
    EXPECT_EQ(lemmatizer.Lemmatize("идёт"), "идти");
    EXPECT_EQ(lemmatizer.Lemmatize("детей"), "дитя");
}

TEST(RussianLemmatizerTest, NormalizesRussianCaseAndYoAndPreservesUnknownWords) {
    const RussianLemmatizer lemmatizer;
    EXPECT_EQ(lemmatizer.Lemmatize("МАШИНОЙ"), "машина");
    EXPECT_EQ(lemmatizer.Lemmatize("САМОЛЁТАМИ"), "самолет");
    EXPECT_EQ(lemmatizer.Lemmatize("квазибубликология"), "квазибубликология");
}

TEST(RussianLemmatizerTest, LeavesNonRussianAndMixedTokensUnchangedAndValidatesUtf8) {
    const RussianLemmatizer lemmatizer;
    for (const auto* token : {"", "C++", "HELLO", "123", "авиа2026", "hello-русский"}) {
        EXPECT_EQ(lemmatizer.Lemmatize(token), token);
    }
    EXPECT_THROW(lemmatizer.Lemmatize("bad\xff"), std::runtime_error);
}

TEST(RussianLemmatizerTest, IsIdempotentForHeadwordsAndIrregularForms) {
    const RussianLemmatizer lemmatizer;
    for (const auto* token : {"машинами", "людьми", "шёл", "детей", "красными", "самолёты", "сталь"}) {
        const auto lemma = lemmatizer.Lemmatize(token);
        EXPECT_EQ(lemmatizer.Lemmatize(lemma), lemma);
    }
}

TEST(LemmaDictionaryTest, ResolvesAmbiguityDeterministicallyAndPrefersAHeadword) {
    std::istringstream first("стать\tстали\tV\nсталь\tстали\tN\nстать\tсталь\tV\nсталь\tсталь\tN\n");
    std::istringstream second("сталь\tсталь\tN\nстать\tсталь\tV\nсталь\tстали\tN\nстать\tстали\tV\n");
    const LemmaDictionary a(first);
    const LemmaDictionary b(second);
    EXPECT_EQ(a.Lookup("стали"), "сталь");
    EXPECT_EQ(a.Lookup("сталь"), "сталь");
    EXPECT_EQ(a.Lookup("стали"), b.Lookup("стали"));
    EXPECT_EQ(a.Lookup("сталь"), b.Lookup("сталь"));
}

TEST(LemmaDictionaryTest, HandlesDuplicatesCrLfEmptyInputAndUnsupportedTokens) {
    std::istringstream input("\r\nмашина\tмашины\tN\r\nмашина\tмашины\tN\r\nword\twords\tN\r\n");
    const LemmaDictionary dictionary(input);
    EXPECT_EQ(dictionary.size(), 2);
    EXPECT_EQ(dictionary.Lookup("машины"), "машина");
    std::istringstream empty;
    EXPECT_EQ(LemmaDictionary(empty).Lookup("кот"), "кот");
}

TEST(LemmaDictionaryTest, RejectsMalformedRecordsAndReadErrors) {
    for (const auto* text :
         {"один\n", "\tдва\tN\n", "один\t\tN\n", "один\tдва\t\n", "a\tb\tc\td\n", "кот\tbad\xff\tN\n"}) {
        std::istringstream input(text);
        EXPECT_THROW(LemmaDictionary{input}, std::runtime_error);
    }
    std::istringstream broken;
    broken.setstate(std::ios::badbit);
    EXPECT_THROW(LemmaDictionary{broken}, std::runtime_error);
}

class LemmaSearchTest : public ::testing::Test {
   protected:
    void SetUp() override {
        const auto corpus = files_.Write("lemma.tsv",
                                         "A\thttps://test/0\tмашиной шёл\n"
                                         "B\thttps://test/1\tмашины идут\n"
                                         "C\thttps://test/2\tлюди шли\n"
                                         "D\thttps://test/3\tчеловек идёт\n"
                                         "E\thttps://test/4\tсталь сталь\n");
        index_ = indexing::Indexer{}.Build(corpus.string());
    }
    search_test::TestFiles files_;
    indexing::Index index_;
};

TEST_F(LemmaSearchTest, SeparatesExactStemAndLemmaModesAndPreservesSourceTerms) {
    const boolsearch::BooleanSearch search(index_);
    EXPECT_EQ(search.Search("машина", boolsearch::MatchMode::kLemma), (indexing::DocList{0, 1}));
    EXPECT_TRUE(search.Search("машина", boolsearch::MatchMode::kExact).empty());
    EXPECT_EQ(search.Search("человеком", boolsearch::MatchMode::kLemma), (indexing::DocList{2, 3}));
    EXPECT_EQ(search.Search("человеком", boolsearch::MatchMode::kStem), (indexing::DocList{3}));
    EXPECT_NE(index_.Find("машиной"), nullptr);
    EXPECT_EQ(index_.Find("идти"), nullptr);
}

TEST_F(LemmaSearchTest, AppliesLemmasInsideBooleanOperatorsNegationsAndPhrases) {
    const boolsearch::BooleanSearch search(index_);
    const auto mode = boolsearch::MatchMode::kLemma;
    EXPECT_EQ(search.Search("человеком && идти", mode), (indexing::DocList{2, 3}));
    EXPECT_EQ(search.Search("!человеком", mode), (indexing::DocList{0, 1, 4}));
    EXPECT_EQ(search.Search("«человек идти»", mode), (indexing::DocList{2, 3}));
    EXPECT_EQ(search.Search("«идти человек»", mode), indexing::DocList{});
    EXPECT_EQ(search.Search("(машина || человеком) !сталь", mode), (indexing::DocList{0, 1, 2, 3}));
    EXPECT_EQ(search.Search("человек && идти", mode, {.use_jumps = false}), search.Search("человек && идти", mode));
}

TEST_F(LemmaSearchTest, RanksWithMergedLemmaTfAndConsistentCosineNorms) {
    const boolsearch::BooleanSearch search(index_);
    const ranking::RankedSearch ranked(index_, search);
    const auto result = ranked.Search("человеком идти", boolsearch::MatchMode::kLemma);
    EXPECT_FALSE(result.strict);
    ASSERT_EQ(result.hits.size(), 4);
    for (const auto& hit : result.hits) {
        EXPECT_TRUE(std::isfinite(hit.score));
        EXPECT_GT(hit.score, 0);
        EXPECT_LE(hit.score, 1 + 1e-12);
    }
    const auto strict = ranked.Search("человеком && идти", boolsearch::MatchMode::kLemma);
    EXPECT_TRUE(strict.strict);
    EXPECT_EQ(strict.hits.size(), 2);
    const auto* steel = search.lemmas().Find("сталь");
    ASSERT_NE(steel, nullptr);
    EXPECT_EQ(steel->frequencies, (std::vector<std::uint32_t>{2}));
}

TEST(MatchModeTest, AcceptsLemmaWithoutChangingExistingDefaultModes) {
    EXPECT_EQ(boolsearch::MatchModes::Parse("lemma"), boolsearch::MatchMode::kLemma);
    EXPECT_EQ(boolsearch::MatchModes::Name(boolsearch::MatchMode::kLemma), "lemma");
}

}  // namespace lemmatization
