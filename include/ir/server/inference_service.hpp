#pragma once

#include <functional>
#include <memory>
#include <string>

#include <nlohmann/json.hpp>

#include "ir/metrics/metrics_hub.hpp"
#include "ir/routing/router.hpp"
#include "ir/upstream/openai_protocol.hpp"
#include "ir/upstream/upstream_client.hpp"

namespace ir {

// A request that has been parsed and routed, ready to be sent upstream.
struct PreparedRequest {
  RoutedRequest route;
  ApiKind kind = ApiKind::ChatCompletions;
  bool stream = false;
  std::string upstream_body;  // client body with only "model" rewritten
};

// Application service: parse -> route -> forward -> measure -> publish. It is
// transport-agnostic; the HTTP layer only adapts requests and responses.
class InferenceService {
 public:
  InferenceService(std::shared_ptr<const Router> router, std::shared_ptr<UpstreamClient> upstream,
                   std::shared_ptr<const MetricsHub> hub);

  // Throws std::invalid_argument for malformed requests.
  // Takes the body by value: it is rewritten in place, never copied.
  [[nodiscard]] PreparedRequest prepare(nlohmann::json body, ApiKind kind) const;

  [[nodiscard]] UpstreamResponse execute(const PreparedRequest& request);

  // Relays a successful upstream stream to `downstream`. The returned
  // response carries the status and, for failures, the upstream error body.
  // When `stopping` turns true the stream is cut and recorded as
  // kRouterStopping (not as a client disconnect).
  using StopCheck = std::function<bool()>;
  UpstreamResponse execute_stream(const PreparedRequest& request,
                                  const UpstreamClient::ChunkSink& downstream,
                                  const StopCheck& stopping = {});

 private:
  std::shared_ptr<const Router> router_;
  std::shared_ptr<UpstreamClient> upstream_;
  std::shared_ptr<const MetricsHub> hub_;
};

}  // namespace ir
