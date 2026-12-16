#ifndef SEARCH_INTEGRATION_TESTS_INCLUDE_WORKSPACE_HPP_
#define SEARCH_INTEGRATION_TESTS_INCLUDE_WORKSPACE_HPP_

#include <filesystem>
#include <string>
#include <string_view>

namespace integration {

class Workspace {
   public:
    Workspace();
    ~Workspace();
    Workspace(const Workspace&) = delete;
    Workspace& operator=(const Workspace&) = delete;

    std::filesystem::path Path(std::string_view name) const;
    std::filesystem::path Write(std::string_view name, std::string_view bytes) const;
    std::string Read(std::string_view name) const;
    void Evidence(std::string_view name, std::string_view bytes) const;
    static std::string ReadFile(const std::filesystem::path& path);

   private:
    void PreserveFailure() const;
    std::filesystem::path path_;
};

}  // namespace integration
#endif  // SEARCH_INTEGRATION_TESTS_INCLUDE_WORKSPACE_HPP_
