#include "ir/server/inference_service.hpp"

#include <chrono>
#include <stdexcept>

namespace ir {
namespace {

using Clock = std::chrono::steady_clock;

double elapsed_ms(Clock::time_point from, Clock::time_point to) {
  return std::chrono::duration<double, std::milli>(to - from).count();
}

// Builds the record shared by the streamed and the buffered paths.
RequestRecord make_record(const PreparedRequest& request, int status, Clock::time_point started,
                          Clock::time_point first_token, std::uint64_t tokens) {
  const auto finished = Clock::now();
  RequestRecord record;
  record.finished_at = std::chrono::system_clock::now();
  record.backend = request.route.backend.name;
  record.tier = request.route.backend.tier;
  record.reason = request.route.decision.reason;
  record.complexity = request.route.complexity;
  record.streamed = request.stream;
  record.status = status;
  record.latency_ms = elapsed_ms(started, finished);
  record.time_to_first_token_ms = elapsed_ms(started, first_token);
  record.completion_tokens = tokens;

  // Generation speed is measured from the first token, so queueing and
  // prompt processing do not dilute it.
  const double generation_s = std::chrono::duration<double>(finished - first_token).count();
  const double total_s = std::chrono::duration<double>(finished - started).count();
  const double window_s = request.stream && generation_s > 0.0 ? generation_s : total_s;
  record.tokens_per_second = window_s > 0.0 ? static_cast<double>(tokens) / window_s : 0.0;
  return record;
}

}  // namespace

InferenceService::InferenceService(std::shared_ptr<const Router> router,
                                   std::shared_ptr<UpstreamClient> upstream,
                                   std::shared_ptr<const MetricsHub> hub)
    : router_(std::move(router)), upstream_(std::move(upstream)), hub_(std::move(hub)) {
  if (!router_ || !upstream_ || !hub_) {
    throw std::invalid_argument("inference service requires a router, an upstream and a hub");
  }
}

PreparedRequest InferenceService::prepare(const nlohmann::json& body, ApiKind kind) const {
  const ChatRequest request = parse_request(body, kind);
  PreparedRequest prepared{router_->route(request), kind, request.stream, {}};

  nlohmann::json forwarded = body;
  forwarded["model"] = prepared.route.backend.model;
  if (prepared.stream) {
    // Ask OpenAI-compatible servers to append exact usage to the stream.
    forwarded["stream_options"] = {{"include_usage", true}};
  }
  prepared.upstream_body = forwarded.dump();
  return prepared;
}

UpstreamResponse InferenceService::execute(const PreparedRequest& request) {
  const auto started = Clock::now();
  auto response = upstream_->post(request.route.backend, std::string(upstream_path(request.kind)),
                                  request.upstream_body);

  std::uint64_t tokens = 0;
  if (response.status >= 200 && response.status < 300) {
    const auto parsed = nlohmann::json::parse(response.body, nullptr, false);
    if (!parsed.is_discarded()) tokens = completion_tokens(parsed);
  }
  const auto finished = Clock::now();
  hub_->publish(make_record(request, response.status, started, finished, tokens));
  return response;
}

int InferenceService::execute_stream(const PreparedRequest& request,
                                     const UpstreamClient::ChunkSink& downstream) {
  const auto started = Clock::now();
  TokenMeter meter;
  const int status = upstream_->post_stream(
      request.route.backend, std::string(upstream_path(request.kind)), request.upstream_body,
      [&](std::string_view chunk) {
        meter.feed(chunk);
        return downstream(chunk);
      });

  const auto first_token = meter.first_token_at().value_or(Clock::now());
  hub_->publish(make_record(request, status, started, first_token, meter.tokens()));
  return status;
}

}  // namespace ir
