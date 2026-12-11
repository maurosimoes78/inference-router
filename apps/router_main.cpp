// Composition root: picks the configured strategies, adapters and observers
// and wires them together; the routing chain itself comes from the
// configuration factory (build_policy_chain).
#include <chrono>
#include <iostream>

#include <nlohmann/json.hpp>

#include "cli_main.hpp"
#include "shutdown_signal.hpp"
#include "ir/complexity/complexity_estimator.hpp"
#include "ir/config/config.hpp"
#include "ir/metrics/log_observer.hpp"
#include "ir/metrics/metrics_hub.hpp"
#include "ir/metrics/rolling_metrics.hpp"
#include "ir/routing/router.hpp"
#include "ir/server/inference_service.hpp"
#include "ir/server/proxy_server.hpp"
#include "ir/telemetry/telemetry_factory.hpp"
#include "ir/telemetry/telemetry_sampler.hpp"
#include "ir/upstream/httplib_upstream.hpp"

namespace {

std::string usage() {
  return R"(usage: inference-router [options]
  --config <file>      JSON configuration (see config/router.example.json)
  --host <address>     listen address (overrides the configuration)
  --port <port>        listen port (overrides the configuration)
  --telemetry <mode>   )" + ir::telemetry_modes_text() + R"(
  --dashboard <dir>    serve the built dashboard from this directory
  --quiet              do not print one line per request
)";
}

// Two local backends, matching scripts/demo.*, so the router runs without a file.
nlohmann::json default_document() {
  return nlohmann::json::parse(R"({
    "backends": [
      {"name": "light", "tier": "light", "url": "http://127.0.0.1:9001", "model": "light-model"},
      {"name": "heavy", "tier": "heavy", "url": "http://127.0.0.1:9002", "model": "heavy-model"}
    ]})");
}

// Command-line overrides are written into the document so they go through
// the same validation as the file.
ir::Config resolve_config(const CliArgs& args) {
  auto document = args.has("config") ? ir::load_config_document(args.get("config", ""))
                                     : default_document();
  if (args.has("host")) ir::override_setting(document, "listen", "host", args.get("host", ""));
  if (args.has("port")) ir::override_setting(document, "listen", "port", args.get_int("port", 0));
  if (args.has("telemetry")) {
    ir::override_setting(document, "telemetry", "mode", args.get("telemetry", ""));
  }
  if (args.has("dashboard")) ir::override_setting(document, "", "dashboard_dir", args.get("dashboard", ""));
  return ir::parse_config(document);
}

int run(const CliArgs& args) {
  const auto config = resolve_config(args);

  auto hub = std::make_shared<ir::MetricsHub>();
  auto metrics = std::make_shared<ir::RollingMetrics>();
  hub->subscribe(metrics);
  if (!args.has("quiet")) hub->subscribe(std::make_shared<ir::LogObserver>(std::cout));

  auto sampler = std::make_shared<ir::TelemetrySampler>(
      ir::make_telemetry(config.telemetry_mode, std::cerr), hub, config.telemetry_interval);

  auto registry = std::make_shared<const ir::BackendRegistry>(config.backends);
  auto router = std::make_shared<const ir::Router>(
      ir::make_estimator(config.routing.estimator),
      ir::build_policy_chain(config.routing, registry), registry, sampler);
  auto upstream = std::make_shared<ir::HttplibUpstream>(
      ir::HttplibUpstream::Timeouts{config.connect_timeout, config.read_timeout});
  auto service = std::make_shared<ir::InferenceService>(router, upstream, hub);

  ir::ServerOptions options;
  options.host = config.host;
  options.port = config.port;
  options.dashboard_dir = config.dashboard_dir;
  ir::ProxyServer server(options, service, metrics, registry);

  sampler->start();
  server.start();
  std::cout << "inference-router listening on http://" << config.host << ':' << server.port()
            << " (telemetry: " << sampler->source() << ", estimator: " << config.routing.estimator
            << ")\n";
  for (const auto& backend : registry->all()) {
    std::cout << "  " << ir::to_string(backend.tier) << "  " << backend.name << " -> "
              << backend.base_url << " (" << backend.model << ")\n";
  }
  std::cout.flush();

  wait_for_shutdown_signal();

  std::cout << "shutting down\n";
  server.stop();
  sampler->stop();
  return 0;
}

}  // namespace

int main(int argc, char** argv) { return run_cli(argc, argv, usage(), run); }
