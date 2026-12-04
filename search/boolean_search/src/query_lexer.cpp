#include "query_lexer.hpp"

#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace boolsearch {

std::vector<QueryToken> QueryLexer::Run(const std::string& query) const {
    if (query.size() > 65536) {
        throw std::runtime_error("Query exceeds 65536 bytes");
    }
    tokenizer_.Utf8Length(query);

    std::vector<QueryToken> tokens;
    std::size_t units = 0;
    for (std::size_t cursor = 0; cursor < query.size();) {
        const auto start = cursor;
        const auto character = query[cursor];
        if (character == '"' || query.compare(cursor, 2, "«") == 0) {
            Push(tokens, ReadPhrase(query, cursor), units);
        } else if (character == '&' || character == '|') {
            if (cursor + 1 == query.size() || query[cursor + 1] != character) {
                throw std::runtime_error("Expected doubled operator at byte " + std::to_string(cursor + 1));
            }
            Push(tokens, {character == '&' ? QueryKind::kAnd : QueryKind::kOr, {}, cursor, {}, {}}, units);
            cursor += 2;
        } else if (character == '!' || character == '(' || character == ')') {
            const auto kind = character == '!'   ? QueryKind::kNot
                              : character == '(' ? QueryKind::kOpen
                                                 : QueryKind::kClose;
            Push(tokens, {kind, {}, cursor++, {}, {}}, units);
        } else if (character == '/' || query.compare(cursor, 2, "»") == 0) {
            throw std::runtime_error("Unexpected phrase delimiter at byte " + std::to_string(cursor + 1));
        } else {
            while (cursor < query.size() && !Special(query, cursor)) {
                ++cursor;
            }
            for (auto& word : tokenizer_.Tokenize(query.substr(start, cursor - start))) {
                Push(tokens, {QueryKind::kWord, std::move(word), start, {}, {}}, units);
            }
        }
    }
    tokens.push_back({QueryKind::kEnd, {}, query.size(), {}, {}});
    return tokens;
}

QueryToken QueryLexer::ReadPhrase(const std::string& query, std::size_t& cursor) const {
    const auto start = cursor;
    const bool guillemets = query[cursor] != '"';
    const std::string closing = guillemets ? "»" : "\"";
    cursor += guillemets ? 2 : 1;
    const auto content = cursor;
    while (cursor < query.size() && query.compare(cursor, closing.size(), closing) != 0) {
        ++cursor;
    }
    if (cursor == query.size()) {
        throw std::runtime_error("Unterminated phrase at byte " + std::to_string(start + 1));
    }
    auto words = tokenizer_.Tokenize(query.substr(content, cursor - content));
    if (words.empty() || words.size() > 64) {
        throw std::runtime_error("A phrase must contain 1 to 64 terms");
    }
    cursor += closing.size();
    const auto span = ReadSpan(query, cursor);
    return {QueryKind::kPhrase, {}, start, std::move(words), span};
}

std::optional<std::uint32_t> QueryLexer::ReadSpan(const std::string& query, std::size_t& cursor) {
    cursor = SkipSpace(query, cursor);
    if (cursor == query.size() || query[cursor] != '/') {
        return std::nullopt;
    }
    cursor = SkipSpace(query, cursor + 1);
    const auto start = cursor;
    std::uint32_t span = 0;
    while (cursor < query.size() && query[cursor] >= '0' && query[cursor] <= '9') {
        const auto digit = static_cast<std::uint32_t>(query[cursor++] - '0');
        if (span > (std::numeric_limits<std::uint32_t>::max() - digit) / 10) {
            throw std::runtime_error("Phrase distance exceeds uint32");
        }
        span = span * 10 + digit;
    }
    if (cursor == start || (cursor < query.size() && SpaceWidth(query, cursor) == 0 && !Special(query, cursor))) {
        throw std::runtime_error("Phrase distance must be a non-negative integer");
    }
    return span;
}

bool QueryLexer::Special(const std::string& query, std::size_t cursor) {
    const auto c = query[cursor];
    return c == '&' || c == '|' || c == '!' || c == '(' || c == ')' || c == '"' || c == '/' ||
           query.compare(cursor, 2, "«") == 0 || query.compare(cursor, 2, "»") == 0;
}

std::size_t QueryLexer::SpaceWidth(const std::string& query, std::size_t cursor) {
    if (cursor >= query.size()) {
        return 0;
    }
    const auto c = static_cast<unsigned char>(query[cursor]);
    if (c == 32 || (c >= 9 && c <= 13)) {
        return 1;
    }
    for (const auto* space : {"\xc2\x85", "\xc2\xa0", "\xe1\x9a\x80", "\xe2\x80\xa8", "\xe2\x80\xa9", "\xe2\x80\xaf",
                              "\xe2\x81\x9f", "\xe3\x80\x80"}) {
        const std::string value(space);
        if (query.compare(cursor, value.size(), value) == 0) {
            return value.size();
        }
    }
    if (cursor + 2 < query.size() && query.compare(cursor, 2, "\xe2\x80") == 0 &&
        static_cast<unsigned char>(query[cursor + 2]) >= 0x80 && static_cast<unsigned char>(query[cursor + 2]) <= 0x8a) {
        return 3;
    }
    return 0;
}

std::size_t QueryLexer::SkipSpace(const std::string& query, std::size_t cursor) {
    while (const auto width = SpaceWidth(query, cursor)) {
        cursor += width;
    }
    return cursor;
}

void QueryLexer::Push(std::vector<QueryToken>& tokens, QueryToken token, std::size_t& units) {
    units += token.kind == QueryKind::kPhrase ? token.phrase.size() : 1;
    if (units > 4096) {
        throw std::runtime_error("Query exceeds 4096 tokens");
    }
    tokens.push_back(std::move(token));
}

}  // namespace boolsearch
