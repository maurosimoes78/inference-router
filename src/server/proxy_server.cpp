#include "ir/server/proxy_server.hpp"

#include <atomic>
#include <condition_variable>
#include <cstdio>
#include <mutex>
#include <stdexcept>

#include <httplib.h>

#include <nlohmann/json.hpp>

#include "ir/metrics/exporters.hpp"
#include "net/background_listener.hpp"
#include "net/wire_format.hpp"

namespace ir {
namespace {

using nlohmann::json;

constexpr const char* kJson = "application/json";

// Every open stream (completions or dashboard events) holds one thread.
constexpr std::size_t kThreads = 64;

void reply_error(httplib::Response& response, int status, const std::string& message,
                 const char* type) {
  response.status = status;
  response.set_content(net::error_body(message, type).dump(), kJson);
}

void set_route_headers(httplib::Response& response, const RoutedRequest& route) {
  char complexity[16];
  std::snprintf(complexity, sizeof complexity, "%.3f", route.complexity);
  response.set_header("X-Router-Backend", route.backend.name);
  response.set_header("X-Router-Tier", std::string(to_string(route.backend.tier)));
  response.set_header("X-Router-Reason", route.decision.reason);
  response.set_header("X-Router-Complexity", complexity);
}

std::string upstream_failure(const Backend& backend, const UpstreamResponse& upstream) {
  if (upstream.status == 0) return "backend '" + backend.name + "' unreachable: " + upstream.body;
  return "backend '" + backend.name + "' answered " + std::to_string(upstream.status) + ": " +
         upstream.body;
}

// Read-only endpoints may be polled by a dashboard served from another origin.
void allow_cross_origin(httplib::Response& response) {
  response.set_header("Access-Control-Allow-Origin", "*");
}

}  // namespace

struct ProxyServer::Impl {
  ServerOptions options;
  std::shared_ptr<InferenceService> service;
  std::shared_ptr<const MetricsSnapshotSource> metrics;
  std::shared_ptr<const BackendRegistry> registry;

  httplib::Server server;
  net::BackgroundListener listener{server, kThreads};

  std::atomic<bool> stopping{false};
  std::mutex mutex;
  std::condition_variable wake;

  Impl(ServerOptions opts, std::shared_ptr<InferenceService> svc,
       std::shared_ptr<const MetricsSnapshotSource> source,
       std::shared_ptr<const BackendRegistry> backends)
      : options(std::move(opts)),
        service(std::move(svc)),
        metrics(std::move(source)),
        registry(std::move(backends)) {
    if (!service || !metrics || !registry) {
      throw std::invalid_argument("server requires a service, a metrics source and a registry");
    }
    register_routes();
  }

  void register_routes() {
    server.Post("/v1/chat/completions", [this](const httplib::Request& req, httplib::Response& res) {
      proxy(req, res, ApiKind::ChatCompletions);
    });
    server.Post("/v1/completions", [this](const httplib::Request& req, httplib::Response& res) {
      proxy(req, res, ApiKind::Completions);
    });
    server.Get("/v1/models", [this](const httplib::Request&, httplib::Response& res) {
      res.set_content(models().dump(), kJson);
    });
    server.Get("/healthz", [](const httplib::Request&, httplib::Response& res) {
      res.set_content(R"({"status":"ok"})", kJson);
    });
    server.Get("/api/backends", [this](const httplib::Request&, httplib::Response& res) {
      allow_cross_origin(res);
      res.set_content(backends().dump(), kJson);
    });
    server.Get("/api/metrics", [this](const httplib::Request&, httplib::Response& res) {
      allow_cross_origin(res);
      res.set_content(to_json(metrics->snapshot()).dump(), kJson);
    });
    server.Get("/metrics", [this](const httplib::Request&, httplib::Response& res) {
      res.set_content(to_prometheus(metrics->snapshot()), "text/plain; version=0.0.4");
    });
    server.Get("/api/events", [this](const httplib::Request&, httplib::Response& res) {
      allow_cross_origin(res);
      res.set_header("Cache-Control", "no-cache");
      res.set_chunked_content_provider("text/event-stream",
                                       [this](std::size_t, httplib::DataSink& sink) {
                                         return stream_events(sink);
                                       });
    });
    server.set_exception_handler(
        [](const httplib::Request&, httplib::Response& res, const std::exception_ptr& error) {
          std::string message = "internal error";
          try {
            if (error) std::rethrow_exception(error);
          } catch (const std::exception& e) {
            message = e.what();
          } catch (...) {
          }
          reply_error(res, 500, message, "server_error");
        });

    if (!options.dashboard_dir.empty() && !server.set_mount_point("/", options.dashboard_dir)) {
      throw std::runtime_error("dashboard directory not found: " + options.dashboard_dir);
    }
  }

  void proxy(const httplib::Request& req, httplib::Response& res, ApiKind kind) {
    const auto body = json::parse(req.body, nullptr, false);
    if (body.is_discarded()) return reply_error(res, 400, "body is not valid JSON", "invalid_request_error");

    std::shared_ptr<const PreparedRequest> prepared;
    try {
      prepared = std::make_shared<const PreparedRequest>(service->prepare(body, kind));
    } catch (const std::invalid_argument& error) {
      return reply_error(res, 400, error.what(), "invalid_request_error");
    }
    set_route_headers(res, prepared->route);

    if (!prepared->stream) {
      const auto upstream = service->execute(*prepared);
      if (upstream.status == 0) {
        return reply_error(res, 502, upstream_failure(prepared->route.backend, upstream),
                           "upstream_error");
      }
      res.status = upstream.status;
      res.set_content(upstream.body, upstream.content_type.empty() ? kJson : upstream.content_type);
      return;
    }

    res.set_header("Cache-Control", "no-cache");
    res.set_chunked_content_provider(
        "text/event-stream", [this, prepared](std::size_t, httplib::DataSink& sink) {
          relay_stream(*prepared, sink);
          return true;
        });
  }

  // Runs on the HTTP thread after the headers were sent, where an exception
  // would terminate the process, so every failure becomes an SSE error event.
  void relay_stream(const PreparedRequest& prepared, httplib::DataSink& sink) {
    std::string failure;
    try {
      const auto upstream = service->execute_stream(prepared, [this, &sink](std::string_view chunk) {
        return !stopping.load() && sink.write(chunk.data(), chunk.size());
      });
      if (upstream.status < 200 || upstream.status >= 300) {
        failure = upstream_failure(prepared.route.backend, upstream);
      }
    } catch (const std::exception& error) {
      failure = error.what();
    }
    if (!failure.empty()) {
      const auto frame = net::sse_frame(net::error_body(failure, "upstream_error").dump());
      sink.write(frame.data(), frame.size());
    }
    sink.done();
  }

  void set_stopping(bool value) {
    {
      const std::lock_guard lock(mutex);
      stopping = value;
    }
    wake.notify_all();
  }

  bool stream_events(httplib::DataSink& sink) {
    while (!stopping.load()) {
      const auto frame = net::sse_frame(to_json(metrics->snapshot()).dump(), "metrics");
      if (!sink.write(frame.data(), frame.size())) return false;
      std::unique_lock lock(mutex);
      wake.wait_for(lock, options.event_interval, [this] { return stopping.load(); });
    }
    sink.done();
    return true;
  }

  [[nodiscard]] json models() const {
    json data = json::array();
    data.push_back({{"id", "auto"}, {"object", "model"}, {"owned_by", "inference-router"}});
    for (const auto& backend : registry->all()) {
      data.push_back({{"id", backend.name},
                      {"object", "model"},
                      {"owned_by", "inference-router"},
                      {"tier", to_string(backend.tier)},
                      {"upstream_model", backend.model}});
    }
    return {{"object", "list"}, {"data", data}};
  }

  [[nodiscard]] json backends() const {
    json list = json::array();
    for (const auto& backend : registry->all()) {
      list.push_back({{"name", backend.name},
                      {"tier", to_string(backend.tier)},
                      {"url", backend.base_url},
                      {"model", backend.model}});
    }
    return list;
  }
};

ProxyServer::ProxyServer(ServerOptions options, std::shared_ptr<InferenceService> service,
                         std::shared_ptr<const MetricsSnapshotSource> metrics,
                         std::shared_ptr<const BackendRegistry> registry)
    : impl_(std::make_unique<Impl>(std::move(options), std::move(service), std::move(metrics),
                                   std::move(registry))) {}

ProxyServer::~ProxyServer() { stop(); }

void ProxyServer::start() {
  if (impl_->listener.running()) return;
  impl_->set_stopping(false);
  impl_->listener.start(impl_->options.host, impl_->options.port);
}

void ProxyServer::stop() {
  if (!impl_->listener.running()) return;
  impl_->set_stopping(true);
  impl_->listener.stop();
}

int ProxyServer::port() const noexcept { return impl_->listener.port(); }

}  // namespace ir
