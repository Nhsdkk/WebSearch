#include <cstdio>
#include <exception>
#include <iostream>
#include <stdexcept>
#include <string_view>

#include "boolean_search/cli.hpp"

int main(int argc, char* argv[]) {
    if (argc == 2 && (std::string_view(argv[1]) == "--help" || std::string_view(argv[1]) == "-h")) {
        std::cout
            << "Usage: boolean_search INDEX.bin [--mode stem|exact] [--jumps on|off] < queries.txt > results.jsonl\n";
        return 0;
    }
    if (argc < 2 || (argc - 2) % 2 != 0) {
        std::cerr
            << "Usage: boolean_search INDEX.bin [--mode stem|exact] [--jumps on|off] < queries.txt > results.jsonl\n";
        return 1;
    }
    try {
        auto mode = boolsearch::MatchMode::kStem;
        bool jumps = true;
        bool saw_mode = false;
        bool saw_jumps = false;
        for (int i = 2; i < argc; i += 2) {
            const std::string_view option(argv[i]);
            const std::string_view value(argv[i + 1]);
            if (option == "--mode" && !saw_mode) {
                mode = boolsearch::MatchModes::Parse(argv[i + 1]);
                saw_mode = true;
            } else if (option == "--jumps" && !saw_jumps && (value == "on" || value == "off")) {
                jumps = value == "on";
                saw_jumps = true;
            } else {
                throw std::invalid_argument("Expected --mode stem|exact and --jumps on|off without duplicates");
            }
        }
        const auto status = boolsearch::SearchCli{}.Run(argv[1], std::cin, std::cout, std::cerr, mode, jumps);
        // A synchronized stdin may expose a C read error as iostream EOF.
        if (status != 1 && std::ferror(stdin) != 0) {
            std::cerr << "boolean_search: Cannot read search queries\n";
            return 1;
        }
        return status;
    } catch (const std::exception& error) {
        std::cerr << "boolean_search: " << error.what() << '\n';
        return 1;
    }
}
