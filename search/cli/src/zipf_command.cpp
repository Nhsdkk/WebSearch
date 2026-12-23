#include <iomanip>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <string_view>

#include "command_line.hpp"
#include "index_loader.hpp"
#include "output_file.hpp"
#include "zipf_analysis.hpp"

namespace cli {
namespace {

class ZipfSummary {
   public:
    static void PrintModel(const std::optional<analysis::ZipfAnalysis::Model>& model) {
        if (!model) {
            std::cout << "null";
            return;
        }
        std::cout << "{\"c\":" << model->c << ",\"q\":" << model->q << ",\"s\":" << model->s
                  << ",\"log10_rmse\":" << model->log_rmse << '}';
    }
};

}  // namespace

int CommandLine::Zipf(int argc, char** argv) {
    if (argc != 2 && (argc != 4 || std::string_view(argv[2]) != "--table")) {
        throw std::invalid_argument("Expected INDEX.bin [--table RANKS.tsv]");
    }
    const auto index = indexing::IndexLoader{}.Load(argv[1]);
    const auto report = analysis::ZipfAnalysis{}.Run(index);
    if (!report.available) {
        throw std::runtime_error("Zipf analysis requires collection frequencies. Rebuild the index");
    }
    if (argc == 4) {
        OutputFile table(argv[1], argv[3]);
        report.WriteTable(index, table.stream());
        table.Commit();
    }
    std::cout << std::setprecision(17) << "{\"terms\":" << report.terms.size()
              << ",\"tokens\":" << index.statistics().token_count << ",\"zipf\":";
    ZipfSummary::PrintModel(report.zipf);
    std::cout << ",\"mandelbrot\":";
    ZipfSummary::PrintModel(report.mandelbrot);
    std::cout << "}\n";
    return 0;
}

}  // namespace cli
