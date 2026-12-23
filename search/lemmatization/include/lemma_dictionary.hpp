#ifndef WEBSEARCH_SEARCH_LEMMATIZATION_INCLUDE_LEMMA_DICTIONARY_HPP_
#define WEBSEARCH_SEARCH_LEMMATIZATION_INCLUDE_LEMMA_DICTIONARY_HPP_

#include <cstddef>
#include <istream>
#include <string>
#include <vector>

namespace lemmatization {

class LemmaDictionary {
   public:
    explicit LemmaDictionary(std::istream& source);
    LemmaDictionary(const std::string& path, const std::string& supplement);

    std::string Lookup(const std::string& normalized_word) const;
    std::size_t size() const { return entries_.size(); }

   private:
    struct Entry {
        std::string form;
        std::string lemma;
        static bool Before(const Entry& left, const Entry& right);
    };

    void Read(std::istream& source);
    void Prepare();
    std::vector<Entry> entries_;
};

}  // namespace lemmatization
#endif  // WEBSEARCH_SEARCH_LEMMATIZATION_INCLUDE_LEMMA_DICTIONARY_HPP_
