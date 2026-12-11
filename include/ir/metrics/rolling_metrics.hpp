#pragma once

#include <chrono>
#include <deque>
#include <map>
#include <mutex>
#include <string>
#include <vector>

#include "ir/metrics/metrics_observer.hpp"
#include "ir/metrics/metrics_snapshot.hpp"

namespace ir {

// Concrete Observer that aggregates totals, a latency histogram and bounded
// time series for the dashboard.
class RollingMetrics final : public MetricsObserver, public MetricsSnapshotSource {
 public:
  struct Options {
    std::size_t request_history = 240;
    std::size_t gpu_history = 240;
    std::vector<double> latency_buckets_ms{50, 100, 250, 500, 1000, 2500, 5000, 10000, 30000};
  };

  RollingMetrics();
  explicit RollingMetrics(Options options);

  void on_request(const RequestRecord& record) override;
  void on_gpu_sample(const GpuSample& sample) override;

  [[nodiscard]] MetricsSnapshot snapshot() const override;

 private:
  Options options_;
  std::chrono::steady_clock::time_point started_ = std::chrono::steady_clock::now();

  mutable std::mutex mutex_;
  std::uint64_t requests_ = 0;
  std::uint64_t errors_ = 0;
  std::uint64_t tokens_ = 0;
  std::map<std::string, BackendStats> backends_;
  std::map<std::string, std::uint64_t> by_tier_;
  std::map<std::string, std::uint64_t> by_reason_;
  std::vector<std::uint64_t> bucket_counts_;
  double latency_sum_ms_ = 0.0;
  std::deque<RequestPoint> recent_;
  std::deque<GpuSample> gpu_;
};

// Percentile by linear interpolation; `values` need not be sorted. p in [0, 1].
double percentile(std::vector<double> values, double p);

// Category of a routing reason ("complexity 0.71 >= 0.45" -> "complexity"),
// which keeps metric label cardinality bounded.
std::string reason_kind(const std::string& reason);

}  // namespace ir
