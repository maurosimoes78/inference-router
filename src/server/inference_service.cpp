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
// `decode_rate` is the streamed decode speed when it could be measured;
// otherwise the speed is end-to-end (tokens over the whole request).
RequestRecord make_record(const PreparedRequest& request, int status, Clock::time_point started,
                          std::optional<Clock::time_point> first_token, std::uint64_t tokens,
                          std::optional<double> decode_rate) {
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
  // Without any generated output there is no first token to time.
  record.time_to_first_token_ms = first_token ? elapsed_ms(started, *first_token) : 0.0;
  record.completion_tokens = tokens;

  const double total_s = std::chrono::duration<double>(finished - started).count();
  record.tokens_per_second =
      decode_rate.value_or(total_s > 0.0 ? static_cast<double>(tokens) / total_s : 0.0);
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

PreparedRequest InferenceService::prepare(nlohmann::json body, ApiKind kind) const {
  const ChatRequest request = parse_request(body, kind);
  PreparedRequest prepared{router_->route(request), kind, request.stream, {}};
  body["model"] = prepared.route.backend.model;
  prepared.upstream_body = body.dump();
  return prepared;
}

UpstreamResponse InferenceService::execute(const PreparedRequest& request) {
  const auto started = Clock::now();
  auto response = upstream_->post(request.route.backend, std::string(upstream_path(request.kind)),
                                  request.upstream_body);

  std::uint64_t tokens = 0;
  if (response.ok()) {
    const auto parsed = nlohmann::json::parse(response.body, nullptr, false);
    if (!parsed.is_discarded()) tokens = completion_tokens(parsed);
  }
  hub_->publish(make_record(request, response.status, started, std::nullopt, tokens, std::nullopt));
  return response;
}

UpstreamResponse InferenceService::execute_stream(const PreparedRequest& request,
                                                 const UpstreamClient::ChunkSink& downstream,
                                                 const StopCheck& stopping) {
  const auto started = Clock::now();
  TokenMeter meter;
  bool stopped = false;
  auto response = upstream_->post_stream(
      request.route.backend, std::string(upstream_path(request.kind)), request.upstream_body,
      [&](std::string_view chunk) {
        if (stopping && stopping()) {
          stopped = true;
          return false;
        }
        meter.feed(chunk);
        return downstream(chunk);
      });
  if (stopped) response = UpstreamResponse{kRouterStopping, "router is shutting down", ""};

  meter.finish();
  hub_->publish(make_record(request, response.status, started, meter.first_token_at(),
                            meter.tokens(), meter.tokens_per_second()));
  return response;
}

}  // namespace ir
