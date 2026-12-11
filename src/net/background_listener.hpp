#pragma once

#include <string>
#include <thread>

#include <httplib.h>

#include "net/stop_signal.hpp"

namespace ir::net {

// Runs an httplib::Server on its own thread. RAII: the destructor stops the
// server and joins the thread. It owns the server's StopSignal: stop() raises
// it (releasing long-running handlers and refusing new requests), waits for
// the requests in progress, then closes the server. Internal to the library.
class BackgroundListener {
 public:
  static constexpr std::size_t kMaxQueuedRequests = 256;
  static constexpr std::size_t kMaxPayloadBytes = 8u << 20;

  BackgroundListener(httplib::Server& server, std::size_t threads);
  ~BackgroundListener();

  BackgroundListener(const BackgroundListener&) = delete;
  BackgroundListener& operator=(const BackgroundListener&) = delete;

  // Binds (port 0 picks a free one), starts serving and returns the port.
  // Throws std::runtime_error when the address cannot be bound.
  int start(const std::string& host, int port);
  void stop();

  [[nodiscard]] bool running() const noexcept { return thread_.joinable(); }
  [[nodiscard]] int port() const noexcept { return port_; }
  [[nodiscard]] const StopSignal& stop_signal() const noexcept { return stop_signal_; }

 private:
  httplib::Server& server_;
  StopSignal stop_signal_;
  std::thread thread_;
  int port_ = 0;
};

}  // namespace ir::net
