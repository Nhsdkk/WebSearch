#ifndef SEARCH_INTEGRATION_TESTS_INCLUDE_HTTP_CLIENT_HPP_
#define SEARCH_INTEGRATION_TESTS_INCLUDE_HTTP_CLIENT_HPP_

#include <atomic>
#include <optional>
#include <string>
#include <string_view>
#include <userver/formats/json.hpp>

#include "workspace.hpp"

namespace integration {

class HttpClient {
   public:
    struct Response {
        long status = 0;
        std::string body;
        std::string content_type;
        userver::formats::json::Value Json() const;
    };

    explicit HttpClient(std::string socket, Workspace* workspace = nullptr);
    Response Request(const std::string& path, std::optional<std::string_view> payload = std::nullopt,
                     std::string_view content_type = "application/json") const;
    Response Search(const std::string& query, std::string_view page = "1", std::string_view mode = "stem") const;
    Response Upload(std::string_view bytes, const std::string& name = "uploaded.bin") const;
    static std::string Encode(const std::string& text);

   private:
    std::string socket_;
    Workspace* workspace_;
    mutable std::atomic<unsigned> sequence_ = 0;
};

}  // namespace integration
#endif  // SEARCH_INTEGRATION_TESTS_INCLUDE_HTTP_CLIENT_HPP_
