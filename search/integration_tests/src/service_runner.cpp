#include "service_runner.hpp"

#include <chrono>
#include <stdexcept>
#include <thread>
#include <userver/formats/yaml/serialize.hpp>
#include <userver/formats/yaml/value_builder.hpp>
#include <vector>

namespace integration {

ServiceRunner::ServiceRunner(Workspace& workspace)
    : workspace_(workspace), http_(workspace.Path("http").string(), &workspace) {}

void ServiceRunner::Start(const std::filesystem::path& index, const std::filesystem::path& corpus) {
    Configure(index, corpus);
    Launch();
}

void ServiceRunner::Restart() {
    Stop();
    Launch();
}

void ServiceRunner::Stop() { process_.reset(); }

void ServiceRunner::Configure(const std::filesystem::path& index, const std::filesystem::path& corpus) {
    namespace yaml = userver::formats::yaml;
    yaml::ValueBuilder config(yaml::blocking::FromFile(std::string(SEARCH_SOURCE_DIR) + "/service/static_config.yaml"));
    auto components = config["components_manager"]["components"];
    auto listener = components["server"]["listener"];
    for (const auto* key : {"address", "address#env", "address#fallback", "port", "port#env", "port#fallback"}) {
        listener.Remove(key);
    }
    listener["unix-socket"] = workspace_.Path("http").string();
    components["handler-load-index"]["max_request_size"] = 16384;
    auto search = components["search-index"];
    for (const auto* key : {"index-path", "benchmark-queries-path", "tokenizer-corpus-path", "quality-dataset-path",
                            "lemma-quality-dataset-path"}) {
        search.Remove(std::string(key) + "#env");
        search.Remove(std::string(key) + "#fallback");
    }
    search["index-path"] = index.string();
    search["tokenizer-corpus-path"] = corpus.string();
    search["quality-dataset-path"] = workspace_.Path("quality.json").string();
    search["lemma-quality-dataset-path"] = workspace_.Path("lemma-quality.json").string();
    search["frontend-path"] = std::string(SEARCH_SOURCE_DIR) + "/service/frontend/index.html";
    search["benchmark-queries-path"] = workspace_.Write("queries.txt", "машина\n!машина\n").string();
    search["jump-training-path"] = workspace_.Write("train.txt", "машина && документ\n").string();
    search["jump-test-path"] = workspace_.Write("test.txt", "машина && красная\n").string();
    workspace_.Write("config.yaml", yaml::ToString(config.ExtractValue()));
}

std::filesystem::path ServiceRunner::config_path() const { return workspace_.Path("config.yaml"); }

void ServiceRunner::Launch() {
    using namespace std::chrono_literals;
    const auto label = "service-" + std::to_string(++attempt_);
    const auto errors = workspace_.Path(label + ".stderr");
    process_ = std::make_unique<ProcessRunner>(
        std::vector<std::string>{SEARCH_SERVICE_EXECUTABLE, "-c", config_path().string()}, "/dev/null",
        workspace_.Path(label + ".stdout"), errors);
    const auto deadline = std::chrono::steady_clock::now() + 15s;
    do {
        if (const auto exit = process_->WaitFor(0ms)) {
            throw std::runtime_error("Service exited with " + std::to_string(*exit) + "\n" +
                                     Workspace::ReadFile(errors));
        }
        if (http_.Request("/api/stats").status == 200) {
            return;
        }
        std::this_thread::sleep_for(20ms);
    } while (std::chrono::steady_clock::now() < deadline);
    throw std::runtime_error("Service readiness timed out\n" + Workspace::ReadFile(errors));
}

}  // namespace integration
