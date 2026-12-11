#pragma once

#include <chrono>
#include <cstdint>
#include <string>

#include "ir/domain/http_status.hpp"
#include "ir/domain/tier.hpp"

namespace ir {

// Outcome of one proxied request, published to the metrics observers.
struct RequestRecord {
  std::chrono::system_clock::time_point finished_at{};
  std::string backend;
  Tier tier = Tier::Light;
  std::string reason;
  double complexity = 0.0;
  bool streamed = false;
  int status = 0;
  double latency_ms = 0.0;
  double time_to_first_token_ms = 0.0;
  std::uint64_t completion_tokens = 0;
  double tokens_per_second = 0.0;

  [[nodiscard]] bool ok() const noexcept { return is_success_status(status); }
  [[nodiscard]] bool client_aborted() const noexcept { return status == kClientClosedRequest; }
  [[nodiscard]] bool failed() const noexcept { return !ok() && !client_aborted(); }
};

}  // namespace ir
