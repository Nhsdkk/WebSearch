#include "workspace.hpp"

#include <gtest/gtest.h>
#include <stdlib.h>

#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <system_error>

namespace integration {

Workspace::Workspace() {
    // Keep Unix socket paths below the shorter macOS sockaddr_un limit.
    std::string pattern = "/tmp/bidx-it-XXXXXX";
    if (::mkdtemp(pattern.data()) == nullptr) {
        throw std::runtime_error("Cannot create integration workspace");
    }
    path_ = pattern;
}

Workspace::~Workspace() {
    if (::testing::Test::HasFailure()) {
        PreserveFailure();
    }
    std::error_code ignored;
    std::filesystem::remove_all(path_, ignored);
}

std::filesystem::path Workspace::Path(std::string_view name) const { return path_ / name; }

std::filesystem::path Workspace::Write(std::string_view name, std::string_view bytes) const {
    const auto path = Path(name);
    std::ofstream output(path, std::ios::binary);
    output.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    output.close();
    if (!output) {
        throw std::runtime_error("Cannot write " + path.string());
    }
    return path;
}

std::string Workspace::Read(std::string_view name) const { return ReadFile(Path(name)); }

std::string Workspace::ReadFile(const std::filesystem::path& path) {
    std::ifstream input(path, std::ios::binary);
    if (!input) {
        throw std::runtime_error("Cannot read " + path.string());
    }
    std::string bytes{std::istreambuf_iterator<char>(input), {}};
    if (input.bad()) {
        throw std::runtime_error("Incomplete read of " + path.string());
    }
    return bytes;
}

void Workspace::Evidence(std::string_view name, std::string_view bytes) const {
    const auto directory = std::filesystem::path(SEARCH_IT_ARTIFACTS) / "examples";
    std::filesystem::create_directories(directory);
    std::ofstream output(directory / name, std::ios::binary);
    output.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    output.close();
    if (!output) {
        throw std::runtime_error("Cannot save integration evidence");
    }
}

void Workspace::PreserveFailure() const {
    try {
        const auto* test = ::testing::UnitTest::GetInstance()->current_test_info();
        std::string name = test ? std::string(test->test_suite_name()) + "." + test->name() : "unknown";
        for (auto& character : name) {
            if (character == '/') {
                character = '_';
            }
        }
        const auto target =
            std::filesystem::path(SEARCH_IT_ARTIFACTS) / "failures" / (name + "-" + path_.filename().string());
        std::filesystem::create_directories(target.parent_path());
        std::filesystem::create_directories(target);
        for (const auto& entry : std::filesystem::recursive_directory_iterator(path_)) {
            const auto destination = target / std::filesystem::relative(entry.path(), path_);
            if (entry.is_directory()) {
                std::filesystem::create_directories(destination);
            } else if (entry.is_regular_file()) {
                std::filesystem::copy_file(entry.path(), destination);
            }
        }
        std::cerr << "Integration diagnostics: " << target << '\n';
    } catch (const std::exception& error) {
        std::cerr << "Cannot preserve integration diagnostics: " << error.what() << '\n';
    }
}

}  // namespace integration
