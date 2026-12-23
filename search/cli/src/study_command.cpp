#include <chrono>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>

#include "boolean_search/query.hpp"
#include "command_line.hpp"
#include "index_loader.hpp"

namespace analysis {

class LemmatizationStudy {
   public:
    void Run(const std::string& index_path, const std::string& queries_path) const {
        const auto index = indexing::IndexLoader{}.Load(index_path);
        const boolsearch::BooleanSearch search(index);
        std::ifstream queries(queries_path);
        if (!queries) {
            throw std::runtime_error("Cannot open query TSV");
        }
        std::cout << "id\tmode\ttotal\tmean_ms\ttop_ids\n";
        for (std::string line; std::getline(queries, line);) {
            const auto tab = line.find('\t');
            if (tab == std::string::npos) {
                throw std::runtime_error("Expected query ID and query separated by a tab");
            }
            for (const auto mode :
                 {boolsearch::MatchMode::kExact, boolsearch::MatchMode::kStem, boolsearch::MatchMode::kLemma}) {
                Measure(search, line.substr(0, tab), line.substr(tab + 1), mode);
            }
        }
        if (!queries.eof() || !std::cout) {
            throw std::runtime_error("Query study I/O failure");
        }
    }

   private:
    void Measure(const boolsearch::BooleanSearch& search, const std::string& id, const std::string& query,
                 boolsearch::MatchMode mode) const {
        const auto expected = search.Search(query, mode);
        double mean_ms = 0;
        for (unsigned repeat = 0; repeat < 3; ++repeat) {
            const auto start = std::chrono::steady_clock::now();
            const auto matches = search.Search(query, mode);
            mean_ms += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count() / 3;
            if (matches != expected) {
                throw std::runtime_error("Unstable study results");
            }
        }
        std::cout << id << '\t' << boolsearch::MatchModes::Name(mode) << '\t' << expected.size() << '\t' << mean_ms
                  << '\t';
        for (std::size_t i = 0; i < expected.size() && i < 20; ++i) {
            if (i) {
                std::cout << ',';
            }
            std::cout << expected[i];
        }
        std::cout << '\n';
    }
};

}  // namespace analysis

int cli::CommandLine::Study(int argc, char** argv) {
    if (argc != 3) {
        throw std::invalid_argument("Expected INDEX.bin QUERIES.tsv");
    }
    analysis::LemmatizationStudy{}.Run(argv[1], argv[2]);
    return 0;
}
