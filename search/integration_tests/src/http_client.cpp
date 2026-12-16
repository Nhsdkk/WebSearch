#include "http_client.hpp"

#include <curl/curl.h>

#include <memory>
#include <new>
#include <stdexcept>
#include <utility>

namespace integration {
namespace {

class CurlRuntime {
   public:
    CurlRuntime() {
        if (curl_global_init(CURL_GLOBAL_DEFAULT) != CURLE_OK) {
            throw std::runtime_error("Cannot initialize curl");
        }
    }
    ~CurlRuntime() { curl_global_cleanup(); }
};

class CurlRequest {
   public:
    CurlRequest() {
        static const CurlRuntime runtime;
        handle_.reset(curl_easy_init());
        if (!handle_) {
            throw std::bad_alloc();
        }
    }
    CURL* get() const { return handle_.get(); }
    static void Check(CURLcode code) {
        if (code != CURLE_OK) {
            throw std::runtime_error(curl_easy_strerror(code));
        }
    }
    static std::size_t Receive(char* data, std::size_t size, std::size_t count, void* output) {
        try {
            static_cast<std::string*>(output)->append(data, size * count);
            return size * count;
        } catch (...) {
            return 0;
        }
    }

   private:
    std::unique_ptr<CURL, decltype(&curl_easy_cleanup)> handle_{nullptr, curl_easy_cleanup};
};
}  // namespace

HttpClient::HttpClient(std::string socket, Workspace* workspace) : socket_(std::move(socket)), workspace_(workspace) {}

userver::formats::json::Value HttpClient::Response::Json() const { return userver::formats::json::FromString(body); }

HttpClient::Response HttpClient::Request(const std::string& path, std::optional<std::string_view> payload,
                                         std::string_view content_type) const {
    CurlRequest request;
    Response response;
    const auto url = "http://localhost" + path;
    const auto check = CurlRequest::Check;
    check(curl_easy_setopt(request.get(), CURLOPT_URL, url.c_str()));
    check(curl_easy_setopt(request.get(), CURLOPT_UNIX_SOCKET_PATH, socket_.c_str()));
    check(curl_easy_setopt(request.get(), CURLOPT_NOPROXY, "*"));
    check(curl_easy_setopt(request.get(), CURLOPT_TIMEOUT_MS, 5000L));
    check(curl_easy_setopt(request.get(), CURLOPT_NOSIGNAL, 1L));
    check(curl_easy_setopt(request.get(), CURLOPT_WRITEFUNCTION, CurlRequest::Receive));
    check(curl_easy_setopt(request.get(), CURLOPT_WRITEDATA, &response.body));
    std::unique_ptr<curl_slist, decltype(&curl_slist_free_all)> headers(nullptr, curl_slist_free_all);
    if (payload) {
        const auto header = "Content-Type: " + std::string(content_type);
        headers.reset(curl_slist_append(nullptr, header.c_str()));
        if (!headers) {
            throw std::bad_alloc();
        }
        check(curl_easy_setopt(request.get(), CURLOPT_HTTPHEADER, headers.get()));
        check(curl_easy_setopt(request.get(), CURLOPT_POSTFIELDSIZE_LARGE, static_cast<curl_off_t>(payload->size())));
        check(curl_easy_setopt(request.get(), CURLOPT_POSTFIELDS, payload->data()));
    }

    const auto result = curl_easy_perform(request.get());
    if (result != CURLE_COULDNT_CONNECT) {
        check(result);
        check(curl_easy_getinfo(request.get(), CURLINFO_RESPONSE_CODE, &response.status));
        char* type = nullptr;
        check(curl_easy_getinfo(request.get(), CURLINFO_CONTENT_TYPE, &type));
        response.content_type = type ? type : "";
    }
    if (workspace_) {
        workspace_->Write("http-" + std::to_string(sequence_.fetch_add(1)) + ".log",
                          path + "\nHTTP " + std::to_string(response.status) + "\n" + response.body);
    }
    return response;
}

HttpClient::Response HttpClient::Search(const std::string& query, std::string_view page, std::string_view mode) const {
    return Request("/api/search?q=" + Encode(query) + "&page=" + std::string(page) + "&mode=" + std::string(mode));
}

HttpClient::Response HttpClient::Upload(std::string_view bytes, const std::string& name) const {
    return Request("/api/index/load?filename=" + Encode(name), bytes, "application/octet-stream");
}

std::string HttpClient::Encode(const std::string& text) {
    CurlRequest request;
    std::unique_ptr<char, decltype(&curl_free)> encoded(
        curl_easy_escape(request.get(), text.data(), static_cast<int>(text.size())), curl_free);
    if (!encoded) {
        throw std::bad_alloc();
    }
    return encoded.get();
}

}  // namespace integration
