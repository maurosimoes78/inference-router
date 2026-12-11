#pragma once

#include <chrono>
#include <memory>
#include <string>

namespace ir {

// A stand-in for an OpenAI-compatible inference server, used by the demo and
// the integration tests. It produces deterministic text at a configurable
// speed, streamed (SSE) or buffered, and reports exact token usage.
// Facade over the HTTP stack, with the implementation behind a PIMPL.
class FakeUpstreamServer {
 public:
  struct Options {
    std::string host = "127.0.0.1";
    int port = 0;  // 0 picks a free port
    std::string model = "fake-model";
    double tokens_per_second = 60.0;
    std::chrono::milliseconds first_token_delay{50};
    int default_max_tokens = 64;
  };

  explicit FakeUpstreamServer(Options options);
  ~FakeUpstreamServer();

  FakeUpstreamServer(const FakeUpstreamServer&) = delete;
  FakeUpstreamServer& operator=(const FakeUpstreamServer&) = delete;

  void start();
  void stop();
  [[nodiscard]] int port() const noexcept;
  [[nodiscard]] std::string base_url() const;
  [[nodiscard]] unsigned long long requests_served() const noexcept;

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace ir
