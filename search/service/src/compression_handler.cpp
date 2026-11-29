#include <cstdint>
#include <exception>
#include <stdexcept>
#include <string>
#include <userver/formats/json.hpp>
#include <userver/server/http/http_method.hpp>
#include <userver/server/http/http_status.hpp>
#include <utility>

#include "analysis_response.hpp"
#include "compression_benchmark.hpp"
#include "handlers.hpp"

namespace search_web {
namespace {
using detail::AnalysisResponse;
using userver::formats::json::Type;
using userver::formats::json::ValueBuilder;
using userver::server::http::HttpRequest;
using userver::server::http::HttpStatus;

class CompressionResponse {
   public:
    static void AddReport(ValueBuilder& body, const analysis::CompressionBenchmark::Report& report);
};
}  // namespace

std::string CompressionHandler::HandleRequest(HttpRequest& request, userver::server::request::RequestContext&) const {
    const auto snapshot = search_index_.Snapshot();
    const bool configuration = request.GetMethod() == userver::server::http::HttpMethod::kGet ||
                               request.GetMethod() == userver::server::http::HttpMethod::kHead;
    auto body = AnalysisResponse::Metadata(*snapshot);
    body["available"] = snapshot->index().has_coordinates();
    body["repetitions"] = 3;
    body["max_repetitions"] = 20;
    body["warmup_per_group_encoding"] = 1;
    if (!snapshot->index().has_coordinates()) {
        body[configuration ? "reason" : "error"] = "Rebuild as BIDX 2.0 to benchmark positional compression";
        return AnalysisResponse::Json(request, std::move(body),
                                      configuration ? HttpStatus::kOk : HttpStatus::kBadRequest);
    }
    if (configuration) {
        return AnalysisResponse::Json(request, std::move(body));
    }

    try {
        std::uint32_t repetitions = 3;
        if (!request.RequestBody().empty()) {
            const auto options = userver::formats::json::FromString(request.RequestBody());
            if (!options.IsObject()) {
                throw std::invalid_argument("Benchmark body must be an object");
            }
            if (options.HasMember("repetitions")) {
                repetitions = options["repetitions"].As<std::uint32_t>();
            }
        }

        const auto report = analysis::CompressionBenchmark{}.Run(snapshot->index(), repetitions);
        CompressionResponse::AddReport(body, report);
        body["repetitions"] = repetitions;
        body["traversal"] = "decode_and_visit_without_materialization";
        body["search_storage"] = "decoded_arrays_after_load";
        return AnalysisResponse::Json(request, std::move(body));
    } catch (const std::exception& error) {
        body["error"] = error.what();
        return AnalysisResponse::Json(request, std::move(body), HttpStatus::kBadRequest);
    }
}

namespace {
void CompressionResponse::AddReport(ValueBuilder& body, const analysis::CompressionBenchmark::Report& report) {
    body["rare_max_df"] = report.rare_max_df;
    body["medium_max_df"] = report.medium_max_df;
    body["header_directory_bytes"] = report.header_directory_bytes;
    body["document_bytes"] = report.document_bytes;
    body["dictionary_bytes"] = report.dictionary_bytes;
    body["statistics_bytes"] = report.statistics_bytes;
    body["raw_index_bytes"] = report.raw_index_bytes;
    body["compressed_index_bytes"] = report.compressed_index_bytes;
    body["raw_encode_ms"] = report.raw_encode_ms;
    body["compressed_encode_ms"] = report.compressed_encode_ms;
    body["verified_terms"] = report.verified_terms;

    ValueBuilder groups(Type::kArray);
    for (const auto& group : report.groups) {
        ValueBuilder row(Type::kObject);
        row["name"] = group.name;
        row["terms"] = group.terms;
        row["postings"] = group.postings;
        row["positions"] = group.positions;
        row["raw_bytes"] = group.raw_bytes;
        row["compressed_bytes"] = group.compressed_bytes;
        row["raw_scan_ms"] = group.raw_scan_ms;
        row["compressed_scan_ms"] = group.compressed_scan_ms;
        row["checksum"] = group.checksum;
        groups.PushBack(std::move(row));
    }
    body["groups"] = std::move(groups);
}
}  // namespace
}  // namespace search_web
