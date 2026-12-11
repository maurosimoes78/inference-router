#pragma once

#include <string>
#include <thread>

#include <httplib.h>

namespace ir::net {

// Runs an httplib::Server on its own thread. RAII: the destructor stops the
// server and joins the thread. Internal to the library (not installed).
class BackgroundListener {
 public:
  explicit BackgroundListener(httplib::Server& server, std::size_t threads);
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
  std::thread thread_;
  int port_ = 0;
};

}  // namespace ir::net
