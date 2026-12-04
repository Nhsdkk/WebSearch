#include <cstdint>
#include <exception>
#include <stdexcept>
#include <string>
#include <userver/formats/json.hpp>
#include <userver/formats/parse/common_containers.hpp>
#include <userver/server/http/http_method.hpp>
#include <userver/server/http/http_status.hpp>
#include <utility>
#include <vector>

#include "analysis_response.hpp"
#include "handlers.hpp"
#include "jump_benchmark.hpp"

namespace search_web {
namespace {
using detail::AnalysisResponse;
using userver::formats::json::Type;
using userver::formats::json::ValueBuilder;
using userver::server::http::HttpRequest;
using userver::server::http::HttpStatus;

class JumpResponse {
   public:
    static ValueBuilder Pool(const analysis::JumpBenchmark::PoolResult& pool);
    static ValueBuilder Strings(const std::vector<std::string>& values);
    static void AddReport(ValueBuilder& body, const analysis::JumpBenchmark::Report& report,
                          const IndexSnapshot& snapshot);
    static analysis::JumpBenchmarkOptions Options(const HttpRequest& request);
};
}  // namespace

std::string JumpBenchmarkHandler::HandleRequest(HttpRequest& request, userver::server::request::RequestContext&) const {
    const auto snapshot = search_index_.Snapshot();
    const bool configuration = request.GetMethod() == userver::server::http::HttpMethod::kGet ||
                               request.GetMethod() == userver::server::http::HttpMethod::kHead;
    const analysis::JumpBenchmarkOptions defaults;
    auto body = AnalysisResponse::Metadata(*snapshot);
    body["available"] = snapshot->index().has_coordinates();
    body["repetitions"] = defaults.repetitions;
    body["max_repetitions"] = 100;
    body["batch_size"] = defaults.batch_size;
    body["mode"] = boolsearch::MatchModes::Name(defaults.mode);
    body["training_queries"] = JumpResponse::Strings(search_index_.jump_training_queries());
    body["test_queries"] = JumpResponse::Strings(search_index_.jump_test_queries());
    ValueBuilder strides(Type::kArray);
    for (const auto stride : defaults.strides) {
        strides.PushBack(ValueBuilder(stride));
    }
    body["strides"] = std::move(strides);

    if (!snapshot->index().has_coordinates()) {
        body[configuration ? "reason" : "error"] = "Rebuild as BIDX 2.0 or later to run the jump storage study";
        return AnalysisResponse::Json(request, std::move(body),
                                      configuration ? HttpStatus::kOk : HttpStatus::kBadRequest);
    }
    if (configuration) {
        return AnalysisResponse::Json(request, std::move(body));
    }

    try {
        const auto options = JumpResponse::Options(request);
        const analysis::JumpBenchmark::Pools pools{search_index_.jump_training_queries(),
                                                   search_index_.jump_test_queries()};
        const auto report = analysis::JumpBenchmark{}.Run(snapshot->index(), snapshot->engine(), pools, options);
        JumpResponse::AddReport(body, report, *snapshot);
        body["mode"] = boolsearch::MatchModes::Name(options.mode);
        body["repetitions"] = options.repetitions;
        body["batch_size"] = options.batch_size;
        body["warmup_per_query"] = 1;
        body["timing_scope"] = "boolean_query_parse_lookup_intersection_and_result_materialization";
        body["selected_by_training_only"] = true;
        return AnalysisResponse::Json(request, std::move(body));
    } catch (const std::exception& error) {
        body["error"] = error.what();
        return AnalysisResponse::Json(request, std::move(body), HttpStatus::kBadRequest);
    }
}

namespace {
analysis::JumpBenchmarkOptions JumpResponse::Options(const HttpRequest& request) {
    analysis::JumpBenchmarkOptions options;
    if (!request.RequestBody().empty()) {
        const auto body = userver::formats::json::FromString(request.RequestBody());
        if (!body.IsObject()) {
            throw std::invalid_argument("Benchmark body must be an object");
        }
        if (body.HasMember("repetitions")) {
            options.repetitions = body["repetitions"].As<std::uint32_t>();
        }
        if (body.HasMember("batch_size")) {
            options.batch_size = body["batch_size"].As<std::uint32_t>();
        }
        if (body.HasMember("strides")) {
            options.strides = body["strides"].As<std::vector<std::uint32_t>>();
        }
        if (body.HasMember("mode")) {
            options.mode = boolsearch::MatchModes::Parse(body["mode"].As<std::string>());
        }
    }
    options.Validate();
    return options;
}

ValueBuilder JumpResponse::Pool(const analysis::JumpBenchmark::PoolResult& pool) {
    ValueBuilder body(Type::kObject);
    body["mean_ms"] = pool.mean_ms;
    ValueBuilder queries(Type::kArray);
    for (const auto& result : pool.queries) {
        ValueBuilder row(Type::kObject);
        row["query"] = result.query;
        row["hits"] = result.hits;
        row["mean_ms"] = result.mean_ms;
        row["document_comparisons"] = result.counters.document_comparisons;
        row["checkpoint_comparisons"] = result.counters.checkpoint_comparisons;
        row["jumps"] = result.counters.jumps;
        row["skipped_postings"] = result.counters.skipped_postings;
        queries.PushBack(std::move(row));
    }
    body["queries"] = std::move(queries);
    return body;
}

ValueBuilder JumpResponse::Strings(const std::vector<std::string>& values) {
    ValueBuilder array(Type::kArray);
    for (const auto& value : values) {
        array.PushBack(ValueBuilder(value));
    }
    return array;
}

void JumpResponse::AddReport(ValueBuilder& body, const analysis::JumpBenchmark::Report& report,
                             const IndexSnapshot& snapshot) {
    const auto old_skips = snapshot.index().skips() ? snapshot.index().skips()->ByteSize() + 32 : 0;
    const auto base_bytes = snapshot.bytes() - old_skips;
    body["base_index_bytes"] = base_bytes;
    body["minimum_df"] = report.minimum_df;
    body["selected_stride"] = report.selected_stride;
    body["training_baseline"] = Pool(report.training_baseline);
    body["test_baseline"] = Pool(report.test_baseline);
    body["test_selected"] = Pool(report.test_selected);
    body["test_speedup"] =
        report.test_selected.mean_ms == 0 ? 0 : report.test_baseline.mean_ms / report.test_selected.mean_ms;

    ValueBuilder candidates(Type::kArray);
    for (const auto& candidate : report.candidates) {
        ValueBuilder row(Type::kObject);
        row["stride"] = candidate.stride;
        row["checkpoints"] = candidate.checkpoints;
        row["section_bytes"] = candidate.section_bytes;
        row["index_bytes"] = base_bytes + 32 + candidate.section_bytes;
        row["prepare_ms"] = candidate.prepare_ms;
        row["training"] = Pool(candidate.training);
        row["training_speedup"] =
            candidate.training.mean_ms == 0 ? 0 : report.training_baseline.mean_ms / candidate.training.mean_ms;
        candidates.PushBack(std::move(row));
    }
    body["candidates"] = std::move(candidates);
}
}  // namespace
}  // namespace search_web
