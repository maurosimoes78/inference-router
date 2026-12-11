#pragma once

#include <chrono>

#include "ir/upstream/upstream_client.hpp"

namespace ir {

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
