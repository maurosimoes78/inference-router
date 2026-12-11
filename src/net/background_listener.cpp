#include "background_listener.hpp"

#include <stdexcept>

namespace ir::net {

BackgroundListener::BackgroundListener(httplib::Server& server, std::size_t threads)
    : server_(server) {
  // Bounded queue: beyond it new connections are refused instead of waiting
  // behind long-lived streams forever.
  server_.new_task_queue = [threads] { return new httplib::ThreadPool(threads, kMaxQueuedRequests); };
  server_.set_payload_max_length(kMaxPayloadBytes);
}

BackgroundListener::~BackgroundListener() { stop(); }

int BackgroundListener::start(const std::string& host, int port) {
  if (running()) return port_;
  stop_signal_.set(false);
  const int bound = port == 0 ? server_.bind_to_any_port(host)
                              : (server_.bind_to_port(host, port) ? port : -1);
  if (bound <= 0) {
    server_.stop();  // clears the server's failed state so a later start() can work
    throw std::runtime_error("cannot bind " + host + ":" + std::to_string(port));
  }
  port_ = bound;
  thread_ = std::thread([this] { server_.listen_after_bind(); });
  server_.wait_until_ready();
  return port_;
}

void BackgroundListener::stop() {
  if (!running()) return;
  stop_signal_.set(true);   // new requests are refused from here on
  stop_signal_.wait_idle();  // requests already accepted are finished first
  server_.stop();
  thread_.join();
}

}  // namespace ir::net
