#ifndef SEARCH_CLI_INCLUDE_OUTPUT_FILE_HPP_
#define SEARCH_CLI_INCLUDE_OUTPUT_FILE_HPP_

#include <unistd.h>

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>

namespace cli {

class OutputFile {
   public:
    OutputFile(const std::filesystem::path& index, const std::filesystem::path& output) : output_(output) {
        if (std::filesystem::exists(output) &&
            (!std::filesystem::is_regular_file(output) || std::filesystem::equivalent(index, output))) {
            throw std::invalid_argument("Output must be a regular file distinct from the index");
        }
        // Publish only a complete export. A failed rerun must preserve the previous lab dump.
        temporary_ = output.string() + ".XXXXXX";
        const int descriptor = mkstemp(temporary_.data());
        if (descriptor == -1) {
            throw std::runtime_error("Cannot create output file: " + output.string());
        }
        close(descriptor);
        try {
            stream_.exceptions(std::ios::failbit | std::ios::badbit);
            stream_.open(temporary_);
        } catch (...) {
            Discard();
            throw;
        }
    }

    ~OutputFile() { Discard(); }

    std::ostream& stream() { return stream_; }

    void Commit() {
        stream_.close();
        std::filesystem::rename(temporary_, output_);
        temporary_.clear();
    }

   private:
    void Discard() const {
        if (!temporary_.empty()) {
            unlink(temporary_.c_str());
        }
    }

    std::filesystem::path output_;
    std::string temporary_;
    std::ofstream stream_;
};

}  // namespace cli

#endif  // SEARCH_CLI_INCLUDE_OUTPUT_FILE_HPP_
