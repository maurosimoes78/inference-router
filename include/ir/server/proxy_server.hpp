#pragma once

#include <chrono>
#include <memory>
#include <string>

#include "ir/metrics/metrics_snapshot.hpp"
#include "ir/routing/backend_registry.hpp"
#include "ir/server/inference_service.hpp"
#include "ir/server/server_defaults.hpp"

namespace ir {

struct ServerOptions {
  std::string host = std::string(kDefaultListenHost);
  int port = kDefaultListenPort;  // 0 picks a free port
  std::string dashboard_dir;  // served at "/" when set
  std::chrono::milliseconds event_interval{1000};
};

// Facade over the HTTP stack. Exposes the OpenAI-compatible proxy endpoints,
// the metrics API (JSON, SSE, Prometheus) and the dashboard. The HTTP library
// stays behind the PIMPL so it never leaks into other translation units.
class ProxyServer {
 public:
  ProxyServer(ServerOptions options, std::shared_ptr<InferenceService> service,
              std::shared_ptr<const MetricsSnapshotSource> metrics,
              std::shared_ptr<const BackendRegistry> registry);
  ~ProxyServer();

  ProxyServer(const ProxyServer&) = delete;
  ProxyServer& operator=(const ProxyServer&) = delete;

  // Binds and starts serving on a background thread. Throws on bind failure.
  void start();
  void stop();
  [[nodiscard]] int port() const noexcept;

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace ir
