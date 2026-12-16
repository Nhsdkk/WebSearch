#ifndef SEARCH_INTEGRATION_TESTS_INCLUDE_SERVICE_RUNNER_HPP_
#define SEARCH_INTEGRATION_TESTS_INCLUDE_SERVICE_RUNNER_HPP_

#include <filesystem>
#include <memory>
#include <string>

#include "http_client.hpp"
#include "process_runner.hpp"
#include "workspace.hpp"

namespace integration {

class ServiceRunner {
   public:
    explicit ServiceRunner(Workspace& workspace);
    void Configure(const std::filesystem::path& index, const std::filesystem::path& corpus);
    void Start(const std::filesystem::path& index, const std::filesystem::path& corpus);
    void Restart();
    void Stop();
    const HttpClient& http() const { return http_; }
    std::filesystem::path config_path() const;

   private:
    void Launch();
    Workspace& workspace_;
    HttpClient http_;
    unsigned attempt_ = 0;
    std::unique_ptr<ProcessRunner> process_;
};

}  // namespace integration
#endif  // SEARCH_INTEGRATION_TESTS_INCLUDE_SERVICE_RUNNER_HPP_
