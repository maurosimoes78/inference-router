#pragma once

#include <functional>
#include <string>
#include <thread>

#include <httplib.h>

namespace ir::net {

// Runs an httplib::Server on its own thread. RAII: the destructor stops the
// server and joins the thread. `on_stopping(true)` is called before the
// server stops (to release long-running handlers) and `on_stopping(false)`
// before it starts. Internal to the library (not installed).
class BackgroundListener {
 public:
  using StoppingHook = std::function<void(bool stopping)>;

  static constexpr std::size_t kMaxQueuedRequests = 256;
  static constexpr std::size_t kMaxPayloadBytes = 16u << 20;

  BackgroundListener(httplib::Server& server, std::size_t threads, StoppingHook on_stopping = {});
  ~BackgroundListener();

  BackgroundListener(const BackgroundListener&) = delete;
  BackgroundListener& operator=(const BackgroundListener&) = delete;

  // Binds (port 0 picks a free one), starts serving and returns the port.
  // Throws std::runtime_error when the address cannot be bound.
  int start(const std::string& host, int port);
  void stop();

  [[nodiscard]] bool running() const noexcept { return thread_.joinable(); }
  [[nodiscard]] int port() const noexcept { return port_; }

 private:
  httplib::Server& server_;
  StoppingHook on_stopping_;
  std::thread thread_;
  int port_ = 0;
};

}  // namespace ir::net
