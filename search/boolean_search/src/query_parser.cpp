#include "query_parser.hpp"

#include <cstddef>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "phrase_search.hpp"

namespace boolsearch {

BooleanSearch::Evaluation BooleanSearch::Parser::Run() {
    if (current() == Kind::kEnd) {
        return {};
    }
    auto result = ParseExpression(0, false);
    if (current() != Kind::kEnd) {
        Fail("Unexpected token (unmatched closing parenthesis?)");
    }
    return {result.Take(), std::move(positive_terms_), explicit_boolean_};
}

BooleanSearch::Parser::PostingSet BooleanSearch::Parser::ParseExpression(unsigned depth, bool negated) {
    auto result = ParseConjunction(depth, negated);
    while (current() == Kind::kOr) {
        ++cursor_;
        const auto right = ParseConjunction(depth, negated);
        result = PostingSet::Own(Unite(result.documents(), right.documents()));
    }
    return result;
}

BooleanSearch::Parser::PostingSet BooleanSearch::Parser::ParseConjunction(unsigned depth, bool negated) {
    auto result = ParseUnary(depth, negated);
    while (current() == Kind::kAnd || StartsOperand(current())) {
        if (current() == Kind::kAnd) {
            ++cursor_;
        }
        const auto right = ParseUnary(depth, negated);
        if (partial_) {
            result = PostingSet::Own(Unite(result.documents(), right.documents()));
        } else {
            result = PostingSet::Own(
                skipping::PostingIntersection{}.Run(result.View(), right.View(), options_.use_jumps, options_.counters));
        }
    }
    return result;
}

BooleanSearch::Parser::PostingSet BooleanSearch::Parser::ParseUnary(unsigned depth, bool negated) {
    bool negative = false;
    while (current() == Kind::kNot) {
        negative = !negative;
        ++cursor_;
    }

    auto result = PostingSet::Borrow({&empty_});
    if (current() == Kind::kWord) {
        const auto& word = tokens_[cursor_++].word;
        result = PostingSet::Borrow(Lookup(word));
        if (negated == negative) {
            positive_terms_.push_back(word);
        }
    } else if (current() == Kind::kPhrase) {
        if (!index_.has_coordinates()) {
            Fail("Rebuild as BIDX 2.0 or later to enable phrase search");
        }
        const auto& phrase = tokens_[cursor_++];
        std::vector<skipping::PostingView> words;
        for (const auto& word : phrase.phrase) {
            words.push_back(Lookup(word));
            if (negated == negative) {
                positive_terms_.push_back(word);
            }
        }
        result =
            PostingSet::Own(positional::PhraseSearch{}.Run(words, phrase.span, options_.use_jumps, options_.counters));
    } else if (current() == Kind::kOpen) {
        if (depth >= 128) {
            Fail("Parentheses nesting exceeds 128 levels");
        }
        ++cursor_;
        result = ParseExpression(depth + 1, negated != negative);
        if (current() != Kind::kClose) {
            Fail("Expected closing parenthesis");
        }
        ++cursor_;
    } else {
        Fail("Expected a term, phrase, !, or opening parenthesis");
    }

    if (negative) {
        return PostingSet::Own(Complement(result.documents(), index_.documents().size()));
    }
    return result;
}

skipping::PostingView BooleanSearch::Parser::Lookup(const std::string& word) const {
    if (mode_ != MatchMode::kExact) {
        const auto key = forms_.Normalize(word);
        const auto* entry = forms_.Find(key);
        if (!entry) {
            return {&empty_};
        }
        const auto number = static_cast<std::size_t>(entry - forms_.entries().data());
        const auto* jumps = mode_ == MatchMode::kStem ? &catalog_.Stem(number) : catalog_.Lemma(number);
        return {&entry->postings, &entry->frequencies, &entry->positions, jumps};
    }

    const auto* term = index_.Find(word);
    if (!term) {
        return {&empty_};
    }
    const auto number = static_cast<std::size_t>(term - index_.terms().data());
    return {&term->postings, &term->coordinates.frequencies, &term->coordinates.positions, &catalog_.Term(number)};
}

}  // namespace boolsearch
