#ifndef WEBSEARCH_SEARCH_BOOLEAN_SEARCH_SRC_QUERY_PARSER_HPP_
#define WEBSEARCH_SEARCH_BOOLEAN_SEARCH_SRC_QUERY_PARSER_HPP_

#include <cstddef>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "boolean_search/query.hpp"
#include "index.hpp"
#include "posting_intersection.hpp"
#include "query_lexer.hpp"

namespace boolsearch {

class BooleanSearch::Parser {
   public:
    Parser(const indexing::Index& index, const WordFormIndex& forms, const JumpCatalog& catalog,
           const std::string& query, MatchMode mode, bool allow_partial, SearchOptions options)
        : index_(index),
          forms_(forms),
          catalog_(catalog),
          mode_(mode),
          options_(options),
          tokens_(QueryLexer{}.Run(query)) {
        for (const auto& token : tokens_) {
            if (token.kind != QueryKind::kWord && token.kind != QueryKind::kEnd) {
                explicit_boolean_ = true;
            }
        }
        partial_ = allow_partial && !explicit_boolean_;
    }

    Evaluation Run();

   private:
    using Kind = QueryKind;
    using Token = QueryToken;

    // Borrow source lists until an operation produces an owned result. Moving this
    // value never leaves a pointer into its own vector.
    class PostingSet {
       public:
        static PostingSet Borrow(skipping::PostingView view) { return PostingSet(view); }
        static PostingSet Own(indexing::DocList documents) { return PostingSet(std::move(documents)); }
        skipping::PostingView View() const { return owned_ ? skipping::PostingView{&documents_} : view_; }
        const indexing::DocList& documents() const { return *View().documents; }
        indexing::DocList Take() {
            if (owned_) {
                return std::move(documents_);
            }
            return *view_.documents;
        }

       private:
        explicit PostingSet(skipping::PostingView view) : view_(view) {}
        explicit PostingSet(indexing::DocList documents) : documents_(std::move(documents)), owned_(true) {}

        skipping::PostingView view_;
        indexing::DocList documents_;
        bool owned_ = false;
    };

    Kind current() const { return tokens_[cursor_].kind; }
    [[noreturn]] void Fail(const std::string& reason) const {
        throw std::runtime_error(reason + " at byte " + std::to_string(tokens_[cursor_].position + 1));
    }
    static bool StartsOperand(Kind kind) {
        return kind == Kind::kWord || kind == Kind::kPhrase || kind == Kind::kOpen || kind == Kind::kNot;
    }

    PostingSet ParseExpression(unsigned depth, bool negated);
    PostingSet ParseConjunction(unsigned depth, bool negated);
    PostingSet ParseUnary(unsigned depth, bool negated);
    skipping::PostingView Lookup(const std::string& word) const;

    const indexing::Index& index_;
    const WordFormIndex& forms_;
    const JumpCatalog& catalog_;
    MatchMode mode_;
    SearchOptions options_;
    std::vector<Token> tokens_;
    std::size_t cursor_ = 0;
    bool explicit_boolean_ = false;
    bool partial_ = false;
    std::vector<std::string> positive_terms_;
    indexing::DocList empty_;
};

}  // namespace boolsearch
#endif  // WEBSEARCH_SEARCH_BOOLEAN_SEARCH_SRC_QUERY_PARSER_HPP_
