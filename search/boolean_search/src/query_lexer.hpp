#ifndef WEBSEARCH_SEARCH_BOOLEAN_SEARCH_SRC_QUERY_LEXER_HPP_
#define WEBSEARCH_SEARCH_BOOLEAN_SEARCH_SRC_QUERY_LEXER_HPP_

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "tokenizer.hpp"

namespace boolsearch {

enum class QueryKind { kWord, kPhrase, kAnd, kOr, kNot, kOpen, kClose, kEnd };

struct QueryToken {
    QueryKind kind;
    std::string word;
    std::size_t position = 0;
    std::vector<std::string> phrase;
    std::optional<std::uint32_t> span;
};

class QueryLexer {
   public:
    std::vector<QueryToken> Run(const std::string& query) const;

   private:
    QueryToken ReadPhrase(const std::string& query, std::size_t& cursor) const;
    static std::optional<std::uint32_t> ReadSpan(const std::string& query, std::size_t& cursor);
    static bool Special(const std::string& query, std::size_t cursor);
    static std::size_t SpaceWidth(const std::string& query, std::size_t cursor);
    static std::size_t SkipSpace(const std::string& query, std::size_t cursor);
    static void Push(std::vector<QueryToken>& tokens, QueryToken token, std::size_t& units);

    indexing::Tokenizer tokenizer_;
};

}  // namespace boolsearch
#endif  // WEBSEARCH_SEARCH_BOOLEAN_SEARCH_SRC_QUERY_LEXER_HPP_
