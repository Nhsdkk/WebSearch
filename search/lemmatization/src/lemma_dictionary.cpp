#include "lemma_dictionary.hpp"

#include <fstream>
#include <stdexcept>
#include <string>
#include <utility>

#include "manual_merge_sort.hpp"
#include "russian_lemmatizer.hpp"

namespace lemmatization {

LemmaDictionary::LemmaDictionary(std::istream& source) {
    Read(source);
    Prepare();
}

LemmaDictionary::LemmaDictionary(const std::string& path, const std::string& supplement) {
    for (const auto& file : {path, supplement}) {
        std::ifstream source(file);
        if (!source) {
            throw std::runtime_error("Cannot open lemma dictionary: " + file);
        }
        Read(source);
    }
    Prepare();
}

bool LemmaDictionary::Entry::Before(const Entry& left, const Entry& right) {
    if (left.form != right.form) {
        return left.form < right.form;
    }
    const bool left_headword = left.form == left.lemma;
    const bool right_headword = right.form == right.lemma;
    return left_headword != right_headword ? left_headword : left.lemma < right.lemma;
}

void LemmaDictionary::Read(std::istream& source) {
    std::string line;
    std::size_t number = 0;
    while (std::getline(source, line)) {
        ++number;
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        if (line.empty()) {
            continue;
        }
        const auto first = line.find('\t');
        const auto second = first == std::string::npos ? first : line.find('\t', first + 1);
        if (first == std::string::npos || first == 0 || second == std::string::npos || second == first + 1 ||
            second + 1 == line.size() || line.find('\t', second + 1) != std::string::npos) {
            throw std::runtime_error("Invalid lemma TSV record at line " + std::to_string(number));
        }
        Entry entry;
        if (!RussianLemmatizer::NormalizeRussian(line.substr(0, first), entry.lemma) ||
            !RussianLemmatizer::NormalizeRussian(line.substr(first + 1, second - first - 1), entry.form)) {
            continue;
        }
        entries_.push_back({entry.lemma, entry.lemma});
        entries_.push_back(std::move(entry));
    }
    if (source.bad() || (!source.eof() && source.fail())) {
        throw std::runtime_error("Cannot read lemma dictionary");
    }
}

void LemmaDictionary::Prepare() {
    search_common::ManualMergeSort::Sort(entries_);
    std::size_t size = 0;
    for (std::size_t i = 0; i < entries_.size(); ++i) {
        if (size == 0 || entries_[i].form != entries_[size - 1].form) {
            if (size != i) {
                entries_[size] = std::move(entries_[i]);
            }
            ++size;
        }
    }
    entries_.resize(size);
}

std::string LemmaDictionary::Lookup(const std::string& normalized_word) const {
    std::size_t left = 0;
    auto right = entries_.size();
    while (left < right) {
        const auto middle = left + (right - left) / 2;
        if (entries_[middle].form < normalized_word) {
            left = middle + 1;
        } else {
            right = middle;
        }
    }
    return left < entries_.size() && entries_[left].form == normalized_word ? entries_[left].lemma : normalized_word;
}

}  // namespace lemmatization
