#include "background_listener.hpp"

#include <stdexcept>

namespace ir::net {

BackgroundListener::BackgroundListener(httplib::Server& server, std::size_t threads)
    : server_(server) {
  server_.new_task_queue = [threads] { return new httplib::ThreadPool(threads); };
}

BackgroundListener::~BackgroundListener() { stop(); }

int BackgroundListener::start(const std::string& host, int port) {
  if (running()) return port_;
  const int bound = port == 0 ? server_.bind_to_any_port(host)
                              : (server_.bind_to_port(host, port) ? port : -1);
  if (bound <= 0) throw std::runtime_error("cannot bind " + host + ":" + std::to_string(port));
  port_ = bound;
  worker_ = std::thread([this] { server_.listen_after_bind(); });
  server_.wait_until_ready();
  return port_;
}

void BackgroundListener::stop() {
  if (!running()) return;
  server_.stop();
  worker_.join();
}

}  // namespace ir::net
