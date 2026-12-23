#include <cstdio>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>

#include "boolean_search/cli.hpp"
#include "command_line.hpp"
#include "output_file.hpp"

int cli::CommandLine::Search(int argc, char** argv) {
    if (argc < 2 || (argc - 2) % 2 != 0) {
        throw std::invalid_argument("Expected INDEX.bin and option/value pairs. See cli search --help");
    }

    std::optional<boolsearch::MatchMode> mode;
    std::optional<bool> jumps;
    std::optional<bool> force_boolean;
    const char* output_path = nullptr;
    for (int i = 2; i < argc; i += 2) {
        const std::string_view option(argv[i]);
        const std::string_view value(argv[i + 1]);
        if (option == "--mode" && !mode) {
            mode = boolsearch::MatchModes::Parse(argv[i + 1]);
        } else if (option == "--jumps" && !jumps && (value == "on" || value == "off")) {
            jumps = value == "on";
        } else if (option == "--syntax" && !force_boolean && (value == "auto" || value == "boolean")) {
            force_boolean = value == "boolean";
        } else if (option == "--output" && !output_path && !value.empty()) {
            output_path = argv[i + 1];
        } else {
            throw std::invalid_argument("Invalid or repeated search option: " + std::string(option));
        }
    }

    std::optional<OutputFile> file;
    if (output_path) {
        file.emplace(argv[1], output_path);
    }
    auto& output = file ? file->stream() : std::cout;
    const int status =
        boolsearch::SearchCli{}.Run(argv[1], std::cin, output, std::cerr, mode.value_or(boolsearch::MatchMode::kStem),
                                    jumps.value_or(true), force_boolean.value_or(false));
    // A synchronized stdin may expose a C read error as iostream EOF.
    if (status != 1 && std::ferror(stdin) != 0) {
        std::cerr << "cli search: Cannot read search queries\n";
        return 1;
    }
    if (file && status != 1) {
        file->Commit();
        std::cerr << "Search dump: " << output_path << '\n';
    }
    return status;
}
