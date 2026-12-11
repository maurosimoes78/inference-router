#pragma once

#include <functional>
#include <string>
#include <string_view>

#include "ir/domain/backend.hpp"
#include "ir/domain/http_status.hpp"

namespace ir {

// Status recorded when the downstream client went away mid-stream (the
// convention nginx uses), so it is neither a success nor a backend failure.
inline constexpr int kClientClosedRequest = 499;

struct UpstreamResponse {
  int status = 0;
  std::string body;
  std::string content_type;

  [[nodiscard]] bool ok() const noexcept { return is_success_status(status); }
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

}  // namespace ir
