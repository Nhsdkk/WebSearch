#include <exception>
#include <iostream>
#include <string_view>

#include "command_line.hpp"

namespace cli {
namespace {

constexpr std::string_view kUsage =
    "Usage:\n"
    "  cli index CORPUS.tsv INDEX.bin [--compression raw32|vbyte] [--skip-stride N]\n"
    "  cli search INDEX.bin [--mode stem|lemma|exact] [--syntax auto|boolean] [--jumps on|off]\n"
    "             [--output FILE.jsonl] < queries.txt\n"
    "  cli study INDEX.bin QUERIES.tsv\n"
    "  cli tokenize CORPUS.tsv [--repetitions N]\n"
    "  cli zipf INDEX.bin [--table RANKS.tsv]\n"
    "  cli compression INDEX.bin [--repetitions N]\n"
    "  cli jumps INDEX.bin TRAIN.txt TEST.txt [--repetitions N]\n"
    "\n"
    "Search: one query per line on stdin, JSON Lines on stdout by default.\n"
    "Syntax: auto ranks partial matches for plain words, boolean requires all of them.\n"
    "Corpus: escaped UTF-8 TSV with title, URL and text, without a header.\n"
    "Study: one query ID and query per line, separated by a tab.\n";

}  // namespace

int CommandLine::Run(int argc, char** argv) {
    if (argc < 2) {
        std::cerr << kUsage;
        return 1;
    }

    const std::string_view command(argv[1]);
    if (argc == 2 && (command == "--help" || command == "-h")) {
        std::cout << kUsage;
        return 0;
    }

    struct Command {
        std::string_view name;
        int (*run)(int, char**);
    };
    static constexpr Command commands[] = {
        {"index", Index}, {"search", Search},           {"study", Study}, {"tokenize", Tokenize},
        {"zipf", Zipf},   {"compression", Compression}, {"jumps", Jumps},
    };
    for (const auto& entry : commands) {
        if (entry.name != command) {
            continue;
        }
        if (argc == 3 && (std::string_view(argv[2]) == "--help" || std::string_view(argv[2]) == "-h")) {
            std::cout << kUsage;
            return 0;
        }
        try {
            const int status = entry.run(argc - 1, argv + 1);
            if (!std::cout.flush()) {
                std::cerr << "cli " << command << ": Cannot write output\n";
                return 1;
            }
            return status;
        } catch (const std::exception& error) {
            std::cerr << "cli " << command << ": " << error.what() << '\n';
            return 1;
        }
    }
    std::cerr << "Unknown command: " << command << '\n' << kUsage;
    return 1;
}

}  // namespace cli

int main(int argc, char** argv) { return cli::CommandLine::Run(argc, argv); }
