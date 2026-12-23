#include "corpus_fixture.hpp"

#include <cmath>
#include <stdexcept>
#include <utility>

namespace integration {

CorpusFixture::CorpusFixture(const std::string& name)
    : data_(userver::formats::json::FromString(
          Workspace::ReadFile(std::filesystem::path(SEARCH_IT_FIXTURES) / (name + ".json")))),
      tsv_(Workspace::ReadFile(std::filesystem::path(SEARCH_IT_FIXTURES) / (name + ".tsv"))) {}

std::filesystem::path CorpusFixture::CopyTo(Workspace& workspace, const std::string& name) const {
    return workspace.Write(name, tsv_);
}

std::filesystem::path CorpusFixture::Build(Workspace& workspace, const std::string& name, const std::string& encoding,
                                           unsigned stride) const {
    const auto source = CopyTo(workspace, name + ".tsv");
    const auto path = workspace.Path(name);
    const auto result = ProcessRunner::Execute(workspace, name + "-indexer",
                                               {SEARCH_CLI_EXECUTABLE, "index", source.string(), path.string(),
                                                "--compression", encoding, "--skip-stride", std::to_string(stride)});
    if (result.exit_code != 0 || !result.errors.empty()) {
        throw std::runtime_error("Indexer failed: " + result.errors);
    }
    userver::formats::json::FromString(result.output);
    return path;
}

std::filesystem::path CorpusFixture::Pagination(Workspace& workspace, std::size_t documents) {
    std::string corpus;
    for (std::size_t i = 0; i < documents; ++i) {
        corpus += "!\thttps://page.test/" + std::to_string(i) + "\tneedle\n";
    }
    const auto source = workspace.Write("pages.tsv", corpus);
    const auto path = workspace.Path("pages.bin");
    const auto result = ProcessRunner::Execute(workspace, "pages-indexer",
                                               {SEARCH_CLI_EXECUTABLE, "index", source.string(), path.string()});
    if (result.exit_code != 0) {
        throw std::runtime_error(result.errors);
    }
    return path;
}

std::string CorpusFixture::Stem(const std::string& token) const {
    return data_["stems"].HasMember(token) ? data_["stems"][token].As<std::string>() : token;
}

std::vector<std::string> CorpusFixture::Tokens(std::size_t document, const std::string& mode) const {
    std::vector<std::string> result;
    for (const auto& value : data_["documents"][document]["tokens"]) {
        const auto token = value.As<std::string>();
        result.push_back(mode == "stem" ? Stem(token) : token);
    }
    return result;
}

std::vector<TermCount> CorpusFixture::Terms(const std::string& mode) const {
    std::vector<TermCount> terms;
    for (std::size_t d = 0; d < data_["documents"].GetSize(); ++d) {
        const auto words = Tokens(d, mode);
        for (std::size_t i = 0; i < words.size(); ++i) {
            std::size_t found = 0;
            while (found < terms.size() && terms[found].text != words[i]) {
                ++found;
            }
            if (found == terms.size()) {
                terms.push_back({words[i]});
            }
            ++terms[found].frequency;
            bool first_in_document = true;
            for (std::size_t j = 0; j < i; ++j) {
                if (words[j] == words[i]) {
                    first_in_document = false;
                }
            }
            terms[found].documents += first_in_document;
        }
    }
    for (std::size_t i = 1; i < terms.size(); ++i) {
        for (auto j = i; j > 0 && terms[j].text < terms[j - 1].text; --j) {
            std::swap(terms[j], terms[j - 1]);
        }
    }
    return terms;
}

std::vector<ExpectedHit> CorpusFixture::Expected(const userver::formats::json::Value& query) const {
    const auto mode = query["mode"].As<std::string>();
    const auto vocabulary = Terms(mode);
    const auto documents = data_["documents"].GetSize();
    std::vector<std::string> query_words;
    for (const auto& word : query["positive_terms"]) {
        const auto token = word.As<std::string>();
        query_words.push_back(mode == "stem" ? Stem(token) : token);
    }
    std::vector<ExpectedHit> result;
    for (const auto& id : query["ids"]) {
        const auto number = id.As<std::size_t>();
        const auto words = Tokens(number, mode);
        double dot = 0;
        double document_norm = 0;
        double query_norm = 0;
        for (const auto& term : vocabulary) {
            std::size_t tf = 0;
            std::size_t qf = 0;
            for (const auto& word : words) {
                tf += word == term.text;
            }
            for (const auto& word : query_words) {
                qf += word == term.text;
            }
            const auto idf = 1 + std::log((documents + 1.0) / (term.documents + 1.0));
            const auto dw = tf ? (1 + std::log(static_cast<double>(tf))) * idf : 0;
            const auto qw = qf ? (1 + std::log(static_cast<double>(qf))) * idf : 0;
            dot += dw * qw;
            document_norm += dw * dw;
            query_norm += qw * qw;
        }
        const auto denominator = std::sqrt(document_norm) * std::sqrt(query_norm);
        result.push_back({number, denominator == 0 ? 0 : dot / denominator});
    }
    for (std::size_t i = 1; i < result.size(); ++i) {
        for (auto j = i; j > 0; --j) {
            const auto& a = result[j];
            const auto& b = result[j - 1];
            if (a.score < b.score || (a.score == b.score && a.id >= b.id)) {
                break;
            }
            std::swap(result[j], result[j - 1]);
        }
    }
    return result;
}

std::size_t CorpusFixture::TokenCount() const {
    std::size_t count = 0;
    for (const auto& document : data_["documents"]) {
        count += document["tokens"].GetSize();
    }
    return count;
}

std::size_t CorpusFixture::PostingCount() const {
    std::size_t count = 0;
    for (const auto& term : Terms()) {
        count += term.documents;
    }
    return count;
}

std::size_t CorpusFixture::TextBytes() const {
    std::size_t count = 0;
    for (const auto& document : data_["documents"]) {
        count += document["title"].As<std::string>().size() + document["text"].As<std::string>().size();
    }
    return count;
}

std::size_t CorpusFixture::Characters(const std::string& text) {
    std::size_t count = 0;
    for (const unsigned char byte : text) {
        count += (byte & 0xc0) != 0x80;
    }
    return count;
}

std::size_t CorpusFixture::TokenCharacters() const {
    std::size_t count = 0;
    for (const auto& document : data_["documents"]) {
        for (const auto& token : document["tokens"]) {
            count += Characters(token.As<std::string>());
        }
    }
    return count;
}

std::size_t CorpusFixture::TermCharacters() const {
    std::size_t count = 0;
    for (const auto& term : Terms()) {
        count += Characters(term.text);
    }
    return count;
}

}  // namespace integration
