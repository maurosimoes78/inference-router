#pragma once

#include <chrono>
#include <functional>
#include <string>
#include <string_view>

#include "ir/domain/backend.hpp"

namespace ir {

struct UpstreamResponse {
  int status = 0;
  std::string body;
  std::string content_type;
};

// Port to the upstream servers. The application layer talks to this
// interface; HttplibUpstream is the production Adapter and tests plug fakes.
class UpstreamClient {
 public:
  // Receives raw response bytes; returning false aborts the transfer.
  using ChunkSink = std::function<bool(std::string_view chunk)>;

  virtual ~UpstreamClient() = default;

  // status 0 means the backend could not be reached.
  [[nodiscard]] virtual UpstreamResponse post(const Backend& backend, const std::string& path,
                                              const std::string& body) = 0;

  // Streams a 2xx response body into `sink`. A non-2xx body is not streamed:
  // it is returned in the response instead, so callers can report it.
  // status 0 means the backend could not be reached.
  virtual UpstreamResponse post_stream(const Backend& backend, const std::string& path,
                                       const std::string& body, const ChunkSink& sink) = 0;
};

// Adapter over cpp-httplib's blocking client.
class HttplibUpstream final : public UpstreamClient {
 public:
  struct Timeouts {
    std::chrono::milliseconds connect{2000};
    std::chrono::milliseconds read{120000};
  };

  HttplibUpstream();
  explicit HttplibUpstream(Timeouts timeouts);

  [[nodiscard]] UpstreamResponse post(const Backend& backend, const std::string& path,
                                      const std::string& body) override;
  UpstreamResponse post_stream(const Backend& backend, const std::string& path,
                               const std::string& body, const ChunkSink& sink) override;

 private:
  Timeouts timeouts_;
};

}  // namespace ir
