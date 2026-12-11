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
#include "net/http_replies.hpp"

namespace ir {
namespace {

using nlohmann::json;

// Every open stream (completions or dashboard events) holds one thread.
constexpr std::size_t kThreads = 64;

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
  if (upstream.status == kClientClosedRequest) return "the client closed the request";
  return "backend '" + backend.name + "' answered " + std::to_string(upstream.status) + ": " +
         upstream.body;
}

json describe(const Backend& backend) {
  return {{"name", backend.name},
          {"tier", to_string(backend.tier)},
          {"url", backend.base_url},
          {"model", backend.model}};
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
  std::atomic<bool> stopping{false};
  std::mutex mutex;
  std::condition_variable wake;
  // Declared last: it is stopped (and calls set_stopping) before the rest goes.
  net::BackgroundListener listener{server, kThreads, [this](bool value) { set_stopping(value); }};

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
    server.Post(std::string(upstream_path(ApiKind::ChatCompletions)), [this](const httplib::Request& req, httplib::Response& res) {
      proxy(req, res, ApiKind::ChatCompletions);
    });
    server.Post(std::string(upstream_path(ApiKind::Completions)), [this](const httplib::Request& req, httplib::Response& res) {
      proxy(req, res, ApiKind::Completions);
    });
    server.Get(std::string(kModelsPath), [this](const httplib::Request&, httplib::Response& res) {
      net::reply_json(res, models());
    });
    server.Get(net::kHealthPath, [](const httplib::Request&, httplib::Response& res) {
      net::reply_health(res);
    });
    server.Get("/api/backends", [this](const httplib::Request&, httplib::Response& res) {
      allow_cross_origin(res);
      net::reply_json(res, backends());
    });
    server.Get("/api/metrics", [this](const httplib::Request&, httplib::Response& res) {
      allow_cross_origin(res);
      net::reply_json(res, to_json(metrics->snapshot()));
    });
    server.Get("/metrics", [this](const httplib::Request&, httplib::Response& res) {
      res.set_content(to_prometheus(metrics->snapshot()), "text/plain; version=0.0.4");
    });
    server.Get("/api/events", [this](const httplib::Request&, httplib::Response& res) {
      allow_cross_origin(res);
      net::reply_event_stream(res, [this](std::size_t, httplib::DataSink& sink) {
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
          net::reply_error(res, 500, message, net::kServerError);
        });

    if (!options.dashboard_dir.empty() && !server.set_mount_point("/", options.dashboard_dir)) {
      throw std::runtime_error("dashboard directory not found: " + options.dashboard_dir);
    }
  }

  void proxy(const httplib::Request& req, httplib::Response& res, ApiKind kind) {
    // Refuse new work while stopping: the stream body would never be sent.
    if (stopping.load()) return net::reply_error(res, 503, "router is shutting down", net::kServerError);
    const auto body = net::parse_body(req, res);
    if (body.is_discarded()) return;

    std::shared_ptr<const PreparedRequest> prepared;
    try {
      prepared = std::make_shared<const PreparedRequest>(service->prepare(body, kind));
    } catch (const std::invalid_argument& error) {
      return net::reply_error(res, 400, error.what(), net::kInvalidRequestError);
    }
    set_route_headers(res, prepared->route);

    if (!prepared->stream) {
      const auto upstream = service->execute(*prepared);
      if (upstream.status == 0) {
        return net::reply_error(res, 502, upstream_failure(prepared->route.backend, upstream),
                                net::kUpstreamError);
      }
      res.status = upstream.status;
      res.set_content(upstream.body,
                      upstream.content_type.empty() ? net::kJsonType : upstream.content_type);
      return;
    }

    net::reply_event_stream(res, [this, prepared](std::size_t, httplib::DataSink& sink) {
      relay_stream(*prepared, sink);
      return true;
    });
  }

  // Runs on the HTTP thread after the headers were sent, where an exception
  // would terminate the process, so every failure becomes an SSE error event.
  // The 200 status is already on the wire at this point; clients learn about
  // an upstream failure from that final event.
  void relay_stream(const PreparedRequest& prepared, httplib::DataSink& sink) {
    std::string failure;
    try {
      // In-flight streams are drained on stop; only new requests are refused.
      const auto upstream = service->execute_stream(prepared, [&sink](std::string_view chunk) {
        return sink.write(chunk.data(), chunk.size());
      });
      if (!upstream.ok()) failure = upstream_failure(prepared.route.backend, upstream);
    } catch (const std::exception& error) {
      failure = error.what();
    } catch (...) {
      failure = "internal error";
    }
    if (!failure.empty()) {
      const auto frame = net::sse_frame(net::to_text(net::error_body(failure, net::kUpstreamError)));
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
    try {
      while (!stopping.load()) {
        const auto frame = net::sse_frame(net::to_text(to_json(metrics->snapshot())), "metrics");
        if (!sink.write(frame.data(), frame.size())) return false;
        std::unique_lock lock(mutex);
        wake.wait_for(lock, options.event_interval, [this] { return stopping.load(); });
      }
    } catch (...) {
      return false;  // never let an exception escape a content provider
    }
    sink.done();
    return true;
  }

  // OpenAI model list: "auto" plus one entry per backend.
  [[nodiscard]] json models() const {
    const auto entry = [](const std::string& id) {
      return json{{"id", id}, {"object", "model"}, {"owned_by", "inference-router"}};
    };
    json data = json::array({entry("auto")});
    for (const auto& backend : registry->all()) {
      auto model = entry(backend.name);
      model["backend"] = describe(backend);
      data.push_back(std::move(model));
    }
    return {{"object", "list"}, {"data", data}};
  }

  [[nodiscard]] json backends() const {
    json list = json::array();
    for (const auto& backend : registry->all()) list.push_back(describe(backend));
    return list;
  }
};

ProxyServer::ProxyServer(ServerOptions options, std::shared_ptr<InferenceService> service,
                         std::shared_ptr<const MetricsSnapshotSource> metrics,
                         std::shared_ptr<const BackendRegistry> registry)
    : impl_(std::make_unique<Impl>(std::move(options), std::move(service), std::move(metrics),
                                   std::move(registry))) {}

ProxyServer::~ProxyServer() { stop(); }

void ProxyServer::start() { impl_->listener.start(impl_->options.host, impl_->options.port); }

void ProxyServer::stop() { impl_->listener.stop(); }

int ProxyServer::port() const noexcept { return impl_->listener.port(); }

}  // namespace ir
