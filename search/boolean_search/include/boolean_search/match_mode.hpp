#ifndef WEBSEARCH_SEARCH_BOOLEAN_SEARCH_INCLUDE_BOOLEAN_SEARCH_MATCH_MODE_HPP_
#define WEBSEARCH_SEARCH_BOOLEAN_SEARCH_INCLUDE_BOOLEAN_SEARCH_MATCH_MODE_HPP_

#include <stdexcept>
#include <string_view>

namespace boolsearch {
enum class MatchMode { kStem, kExact, kLemma };

class MatchModes {
   public:
    static MatchMode Parse(std::string_view text) {
        if (text == "stem") {
            return MatchMode::kStem;
        }
        if (text == "lemma") {
            return MatchMode::kLemma;
        }
        if (text == "exact") {
            return MatchMode::kExact;
        }
        throw std::invalid_argument("Mode must be stem, lemma or exact");
    }
    static std::string_view Name(MatchMode mode) {
        switch (mode) {
            case MatchMode::kStem:
                return "stem";
            case MatchMode::kLemma:
                return "lemma";
            case MatchMode::kExact:
                return "exact";
        }
        throw std::invalid_argument("Unknown match mode");
    }
};
}  // namespace boolsearch
#endif  // WEBSEARCH_SEARCH_BOOLEAN_SEARCH_INCLUDE_BOOLEAN_SEARCH_MATCH_MODE_HPP_
