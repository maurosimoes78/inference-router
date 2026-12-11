#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "ir/domain/gpu_sample.hpp"
#include "ir/domain/tier.hpp"

namespace ir {

struct BackendStats {
  std::string name;
  Tier tier = Tier::Light;
  std::uint64_t requests = 0;
  std::uint64_t errors = 0;
  std::uint64_t completion_tokens = 0;
  double latency_ms_sum = 0.0;
};

struct LatencyHistogram {
  std::vector<double> upper_bounds_ms;          // ascending, +Inf implied
  std::vector<std::uint64_t> cumulative_counts;  // one per bound
  std::uint64_t count = 0;
  double sum_ms = 0.0;
};

struct RequestPoint {
  std::int64_t timestamp_ms = 0;
  std::string backend;
  Tier tier = Tier::Light;
  double complexity = 0.0;
  double latency_ms = 0.0;
  double time_to_first_token_ms = 0.0;
  double tokens_per_second = 0.0;
  std::uint64_t completion_tokens = 0;
  bool streamed = false;
  bool ok = true;
};

// Immutable copy of the aggregated state; the exporters (JSON, Prometheus)
// only ever read this, never the live aggregator.
struct MetricsSnapshot {
  double uptime_s = 0.0;
  std::uint64_t requests_total = 0;
  std::uint64_t errors_total = 0;
  std::uint64_t completion_tokens_total = 0;

  // Over the recent window.
  double latency_p50_ms = 0.0;
  double latency_p95_ms = 0.0;
  double time_to_first_token_p50_ms = 0.0;
  double tokens_per_second_avg = 0.0;

  std::map<std::string, std::uint64_t> routes_by_tier;
  std::map<std::string, std::uint64_t> routes_by_reason;
  std::vector<BackendStats> backends;
  LatencyHistogram latency;

  std::vector<RequestPoint> recent_requests;
  std::vector<GpuSample> gpu_history;
  std::optional<GpuSample> gpu_latest;
};

// Read side of the aggregator, used by the HTTP layer (Interface Segregation).
class MetricsSnapshotSource {
 public:
  virtual ~MetricsSnapshotSource() = default;
  [[nodiscard]] virtual MetricsSnapshot snapshot() const = 0;
};

}  // namespace ir
