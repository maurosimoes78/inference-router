#include "ir/server/proxy_server.hpp"

#include <cstdio>
#include <stdexcept>

#include <httplib.h>

#include <nlohmann/json.hpp>

#include "ir/metrics/exporters.hpp"
#include "ir/server/api_paths.hpp"
#include "net/background_listener.hpp"
#include "net/http_replies.hpp"

namespace ir {
namespace {

using nlohmann::json;

// Every open stream (completions or dashboard events) holds one thread.
constexpr std::size_t kThreads = 64;

// Largest partial event held back while waiting for its blank line.
constexpr std::size_t kMaxPendingBytes = 1u << 20;

// Longest SSE blank line ("\r\n\r\n") minus one: a separator can start that
// many bytes before the end of what was already searched.
constexpr std::size_t kLongestSeparator = 3;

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
  // Declared last: it stops the server (raising its stop signal) before the
  // members the handlers use go away.
  net::BackgroundListener listener{server, kThreads};

  [[nodiscard]] const net::StopSignal& stop() const noexcept { return listener.stop_signal(); }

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
    net::register_openai_routes(
        server, [this](const httplib::Request& req, httplib::Response& res, ApiKind kind) {
          proxy(req, res, kind);
        });
    server.Get(std::string(kModelsPath), [this](const httplib::Request&, httplib::Response& res) {
      net::reply_json(res, models());
    });
    server.Get(std::string(kApiBackendsPath), [this](const httplib::Request&, httplib::Response& res) {
      allow_cross_origin(res);
      net::reply_json(res, backends());
    });
    server.Get(std::string(kApiMetricsPath), [this](const httplib::Request&, httplib::Response& res) {
      allow_cross_origin(res);
      net::reply_json(res, to_json(metrics->snapshot()));
    });
    server.Get(std::string(kPrometheusPath), [this](const httplib::Request&, httplib::Response& res) {
      res.set_content(to_prometheus(metrics->snapshot()), "text/plain; version=0.0.4");
    });
    server.Get(std::string(kApiEventsPath), [this](const httplib::Request&, httplib::Response& res) {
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
          net::reply_error(res, 500, message, wire::kServerError);
        });

    if (!options.dashboard_dir.empty() && !server.set_mount_point("/", options.dashboard_dir)) {
      throw std::runtime_error("dashboard directory not found: " + options.dashboard_dir);
    }
  }

  void proxy(const httplib::Request& req, httplib::Response& res, ApiKind kind) {
    // Registered before the stop check, so stop() either refuses this request
    // or waits for it; it can never close the server under a stream.
    auto in_flight = stop().enter();
    if (stop().stopping()) {
      return net::reply_error(res, 503, "router is shutting down", wire::kServerError);
    }
    auto parsed = net::read_request(req, res, [this, kind](nlohmann::json&& body) {
      return service->prepare(std::move(body), kind);
    });
    if (!parsed) return;
    const auto prepared = std::make_shared<const PreparedRequest>(std::move(*parsed));
    set_route_headers(res, prepared->route);

    if (!prepared->stream) {
      const auto upstream = service->execute(*prepared);
      if (upstream.status == 0) {
        return net::reply_error(res, 502, upstream_failure(prepared->route.backend, upstream),
                                wire::kUpstreamError);
      }
      res.status = upstream.status;
      res.set_content(upstream.body,
                      upstream.content_type.empty() ? wire::kJsonType : upstream.content_type);
      return;
    }

    net::reply_event_stream(res, [this, prepared, in_flight = std::move(in_flight)](
                                     std::size_t, httplib::DataSink& sink) {
      relay_stream(*prepared, sink);
      return true;
    });
  }

  // Runs on the HTTP thread after the headers were sent, where an exception
  // would terminate the process, so every failure becomes an SSE error event.
  // The 200 status is already on the wire at this point; clients learn about
  // an upstream failure from that final event. Only whole events are relayed:
  // a stream cut mid-event never reaches the client as a broken event. When
  // the router stops, open streams are cancelled with an error event.
  void relay_stream(const PreparedRequest& prepared, httplib::DataSink& sink) {
    std::string pending;         // bytes after the last complete event
    std::size_t searched = 0;    // prefix of `pending` already searched for a blank line
    bool partial_sent = false;   // an oversized event was passed through unfinished
    const auto flush = [&](std::size_t length) {
      const bool written = length == 0 || sink.write(pending.data(), length);
      pending.erase(0, length);
      searched = pending.size();
      return written;
    };
    const auto on_chunk = [&](std::string_view chunk) {
      pending.append(chunk);
      // Only the new bytes (and a separator that may straddle reads) are searched.
      const std::size_t from = searched > kLongestSeparator ? searched - kLongestSeparator : 0;
      std::size_t end = wire::complete_events_length(std::string_view(pending).substr(from));
      if (end > 0) {
        end += from;
        partial_sent = false;
      }
      searched = pending.size();
      // An upstream that never ends an event is passed through rather than
      // buffered without bound.
      if (pending.size() > kMaxPendingBytes) {
        end = pending.size();
        partial_sent = true;
      }
      return flush(end);
    };

    std::string failure;
    try {
      const auto upstream =
          service->execute_stream(prepared, on_chunk, [this] { return stop().stopping(); });
      if (upstream.ok()) {
        flush(pending.size());  // a final event without its blank line
      } else if (upstream.status == kRouterStopping && stop().stopping()) {
        failure = upstream.body;  // cut by our own shutdown, not by the backend
      } else {
        failure = upstream_failure(prepared.route.backend, upstream);
      }
    } catch (const std::exception& error) {
      failure = error.what();
    } catch (...) {
      failure = "internal error";
    }
    if (!failure.empty()) {
      // Close an event that was passed through unfinished, so the error is
      // not glued onto it.
      if (partial_sent) sink.write("\n\n", 2);
      net::write_event(sink, wire::to_text(wire::error_body(failure, wire::kUpstreamError)));
    }
    sink.done();
  }

  bool stream_events(httplib::DataSink& sink) {
    try {
      while (!stop().stopping()) {
        if (!net::write_event(sink, wire::to_text(to_json(metrics->snapshot())), "metrics")) {
          return false;
        }
        stop().wait_for(options.event_interval);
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
      auto model = net::model_entry(id);
      model["owned_by"] = "inference-router";
      return model;
    };
    json data = json::array({entry(std::string(kAutoModel))});
    for (const auto& backend : registry->all()) {
      auto model = entry(backend.name);
      model["backend"] = describe(backend);
      data.push_back(std::move(model));
    }
    return net::model_list(std::move(data));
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
