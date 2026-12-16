#include "process_runner.hpp"

#include <fcntl.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cerrno>
#include <chrono>
#include <csignal>
#include <stdexcept>
#include <system_error>
#include <thread>
#include <utility>

extern char** environ;

namespace integration {

ProcessRunner::ProcessRunner(std::vector<std::string> arguments, const std::filesystem::path& combined_log)
    : ProcessRunner(std::move(arguments), "/dev/null", combined_log, combined_log) {}

ProcessRunner::ProcessRunner(std::vector<std::string> arguments, const std::filesystem::path& input,
                             const std::filesystem::path& output, const std::filesystem::path& errors) {
    if (arguments.empty()) {
        throw std::invalid_argument("Missing process executable");
    }
    std::vector<char*> argv;
    for (auto& argument : arguments) {
        argv.push_back(argument.data());
    }
    argv.push_back(nullptr);

    posix_spawn_file_actions_t actions;
    Check(posix_spawn_file_actions_init(&actions), "Initializing process actions");
    int error = posix_spawn_file_actions_addopen(&actions, STDIN_FILENO, input.c_str(), O_RDONLY, 0);
    if (error == 0) {
        error = posix_spawn_file_actions_addopen(&actions, STDOUT_FILENO, output.c_str(), O_WRONLY | O_CREAT | O_TRUNC,
                                                 0600);
    }
    if (error == 0) {
        error = output == errors ? posix_spawn_file_actions_adddup2(&actions, STDOUT_FILENO, STDERR_FILENO)
                                 : posix_spawn_file_actions_addopen(&actions, STDERR_FILENO, errors.c_str(),
                                                                    O_WRONLY | O_CREAT | O_TRUNC, 0600);
    }
    if (error == 0) {
        error = posix_spawn(&pid_, argv.front(), &actions, nullptr, argv.data(), environ);
    }
    posix_spawn_file_actions_destroy(&actions);
    Check(error, "Starting process");
}

ProcessRunner::~ProcessRunner() { Stop(); }

std::optional<int> ProcessRunner::WaitFor(std::chrono::milliseconds timeout) {
    if (exit_code_) {
        return exit_code_;
    }
    const auto deadline = std::chrono::steady_clock::now() + timeout;
    do {
        int status = 0;
        const auto result = waitpid(pid_, &status, WNOHANG);
        if (result == pid_) {
            pid_ = -1;
            exit_code_ = WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status);
            return exit_code_;
        }
        if (result < 0 && errno != EINTR) {
            throw std::system_error(errno, std::generic_category(), "Waiting for process");
        }
        if (std::chrono::steady_clock::now() >= deadline) {
            return std::nullopt;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    } while (true);
}

void ProcessRunner::Stop() {
    if (pid_ <= 0) {
        return;
    }
    kill(pid_, SIGTERM);
    try {
        if (WaitFor(std::chrono::seconds(2))) {
            return;
        }
    } catch (...) {
        // Destruction must still reap the owned child if waiting failed.
    }
    kill(pid_, SIGKILL);
    while (waitpid(pid_, nullptr, 0) == -1 && errno == EINTR) {
    }
    pid_ = -1;
}

ProcessResult ProcessRunner::Execute(Workspace& workspace, const std::string& name, std::vector<std::string> arguments,
                                     const std::string& input) {
    const auto source = workspace.Write(name + ".stdin", input);
    const auto output = workspace.Path(name + ".stdout");
    const auto errors = workspace.Path(name + ".stderr");
    ProcessRunner process(std::move(arguments), source, output, errors);
    const auto status = process.WaitFor(std::chrono::seconds(10));
    if (!status) {
        process.Stop();
        throw std::runtime_error("Process timed out: " + name + "\n" + Workspace::ReadFile(errors));
    }
    return {*status, Workspace::ReadFile(output), Workspace::ReadFile(errors)};
}

void ProcessRunner::Check(int error, const char* operation) {
    if (error != 0) {
        throw std::system_error(error, std::generic_category(), operation);
    }
}

}  // namespace integration
