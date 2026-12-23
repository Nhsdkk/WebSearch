#include "russian_lemmatizer.hpp"

#include <utf8proc.h>

#include <cstddef>
#include <stdexcept>
#include <string>

namespace lemmatization {

std::string_view RussianLemmatizer::DictionaryFingerprint() { return SEARCH_LEMMA_FINGERPRINT; }

std::size_t RussianLemmatizer::DictionarySize() { return Dictionary().size(); }

std::string RussianLemmatizer::Lemmatize(const std::string& token) const {
    std::string normalized;
    if (!NormalizeRussian(token, normalized)) {
        return token;
    }
    return (dictionary_ ? *dictionary_ : Dictionary()).Lookup(normalized);
}

const LemmaDictionary& RussianLemmatizer::Dictionary() {
    // C++ guarantees thread-safe construction; every index snapshot borrows immutable data.
    static const LemmaDictionary dictionary(SEARCH_LEMMA_DICTIONARY, SEARCH_LEMMA_SUPPLEMENT);
    return dictionary;
}

bool RussianLemmatizer::NormalizeRussian(const std::string& token, std::string& normalized) {
    normalized.clear();
    bool russian = !token.empty();
    for (std::size_t position = 0; position < token.size();) {
        utf8proc_int32_t character = 0;
        const auto remaining = token.size() - position;
        const auto bytes = utf8proc_iterate(reinterpret_cast<const utf8proc_uint8_t*>(token.data() + position),
                                            static_cast<utf8proc_ssize_t>(remaining < 4 ? remaining : 4), &character);
        if (bytes <= 0) {
            throw std::runtime_error("Invalid UTF-8 in lemmatizer input");
        }
        position += static_cast<std::size_t>(bytes);
        character = utf8proc_tolower(character);
        if (character == U'ё') {
            character = U'е';
        }
        russian = russian && character >= U'а' && character <= U'я';
        utf8proc_uint8_t encoded[4];
        const auto count = utf8proc_encode_char(character, encoded);
        normalized.append(reinterpret_cast<const char*>(encoded), static_cast<std::size_t>(count));
    }
    return russian;
}

}  // namespace lemmatization
