#ifndef SEARCH_INTEGRATION_TESTS_INCLUDE_PROCESS_RUNNER_HPP_
#define SEARCH_INTEGRATION_TESTS_INCLUDE_PROCESS_RUNNER_HPP_

#include <sys/types.h>

#include <chrono>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include "workspace.hpp"

namespace integration {

struct ProcessResult {
    int exit_code = 0;
    std::string output;
    std::string errors;
};

class ProcessRunner {
   public:
    ProcessRunner(std::vector<std::string> arguments, const std::filesystem::path& combined_log);
    ProcessRunner(std::vector<std::string> arguments, const std::filesystem::path& input,
                  const std::filesystem::path& output, const std::filesystem::path& errors);
    ~ProcessRunner();
    ProcessRunner(const ProcessRunner&) = delete;
    ProcessRunner& operator=(const ProcessRunner&) = delete;

    std::optional<int> WaitFor(std::chrono::milliseconds timeout);
    void Stop();
    static ProcessResult Execute(Workspace& workspace, const std::string& name, std::vector<std::string> arguments,
                                 const std::string& input = "");

   private:
    static void Check(int error, const char* operation);
    pid_t pid_ = -1;
    std::optional<int> exit_code_;
};

}  // namespace integration
#endif  // SEARCH_INTEGRATION_TESTS_INCLUDE_PROCESS_RUNNER_HPP_
