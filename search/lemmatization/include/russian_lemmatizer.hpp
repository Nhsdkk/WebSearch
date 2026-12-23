#ifndef WEBSEARCH_SEARCH_LEMMATIZATION_INCLUDE_RUSSIAN_LEMMATIZER_HPP_
#define WEBSEARCH_SEARCH_LEMMATIZATION_INCLUDE_RUSSIAN_LEMMATIZER_HPP_

#include <cstddef>
#include <string>
#include <string_view>

#include "lemma_dictionary.hpp"

namespace lemmatization {

// Dictionary lemmas, not stems. Unknown words retain their normalized spelling.
// Ambiguities prefer a matching headword, then the lexically first lemma.
class RussianLemmatizer {
   public:
    RussianLemmatizer() = default;
    explicit RussianLemmatizer(const LemmaDictionary& dictionary) : dictionary_(&dictionary) {}
    static std::string_view DictionaryFingerprint();
    static std::size_t DictionarySize();
    std::string Lemmatize(const std::string& token) const;

    // Folds Russian case and ё/е. Mixed tokens are returned unchanged by Lemmatize.
    static bool NormalizeRussian(const std::string& token, std::string& normalized);

   private:
    static const LemmaDictionary& Dictionary();
    const LemmaDictionary* dictionary_ = nullptr;
};

}  // namespace lemmatization
#endif  // WEBSEARCH_SEARCH_LEMMATIZATION_INCLUDE_RUSSIAN_LEMMATIZER_HPP_
