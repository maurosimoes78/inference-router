#include "ir/metrics/rolling_metrics.hpp"

#include <algorithm>
#include <cmath>
#include <numeric>

namespace ir {
namespace {

std::int64_t epoch_ms(std::chrono::system_clock::time_point at) {
  return std::chrono::duration_cast<std::chrono::milliseconds>(at.time_since_epoch()).count();
}

template <typename T>
void push_bounded(std::deque<T>& queue, T value, std::size_t capacity) {
  queue.push_back(std::move(value));
  while (queue.size() > capacity) queue.pop_front();
}

}  // namespace

double percentile(std::vector<double> values, double p) {
  if (values.empty()) return 0.0;
  std::sort(values.begin(), values.end());
  const double rank = std::clamp(p, 0.0, 1.0) * static_cast<double>(values.size() - 1);
  const auto lower = static_cast<std::size_t>(std::floor(rank));
  const auto upper = static_cast<std::size_t>(std::ceil(rank));
  const double fraction = rank - static_cast<double>(lower);
  return values[lower] + (values[upper] - values[lower]) * fraction;
}

std::string reason_kind(const std::string& reason) {
  const auto end = reason.find_first_of(" (");
  return end == std::string::npos ? reason : reason.substr(0, end);
}

RollingMetrics::RollingMetrics() : RollingMetrics(Options{}) {}

RollingMetrics::RollingMetrics(Options options)
    : options_(std::move(options)), bucket_counts_(options_.latency_buckets_ms.size(), 0) {
  std::sort(options_.latency_buckets_ms.begin(), options_.latency_buckets_ms.end());
}

void RollingMetrics::on_request(const RequestRecord& record) {
  const std::lock_guard lock(mutex_);
  ++requests_;
  tokens_ += record.completion_tokens;
  if (!record.ok()) ++errors_;

  auto& backend = backends_[record.backend];
  backend.name = record.backend;
  backend.tier = record.tier;
  ++backend.requests;
  if (!record.ok()) ++backend.errors;
  backend.completion_tokens += record.completion_tokens;
  backend.latency_ms_sum += record.latency_ms;

  ++by_tier_[std::string(to_string(record.tier))];
  ++by_reason_[reason_kind(record.reason)];

  latency_sum_ms_ += record.latency_ms;
  for (std::size_t i = 0; i < options_.latency_buckets_ms.size(); ++i) {
    if (record.latency_ms <= options_.latency_buckets_ms[i]) ++bucket_counts_[i];
  }

  push_bounded(recent_,
               RequestPoint{epoch_ms(record.finished_at), record.backend, record.tier,
                            record.complexity, record.latency_ms, record.time_to_first_token_ms,
                            record.tokens_per_second, record.completion_tokens, record.streamed,
                            record.ok()},
               options_.request_history);
}

void RollingMetrics::on_gpu_sample(const GpuSample& sample) {
  const std::lock_guard lock(mutex_);
  push_bounded(gpu_, sample, options_.gpu_history);
}

MetricsSnapshot RollingMetrics::snapshot() const {
  MetricsSnapshot snapshot;
  snapshot.uptime_s =
      std::chrono::duration<double>(std::chrono::steady_clock::now() - started_).count();

  const std::lock_guard lock(mutex_);
  snapshot.requests_total = requests_;
  snapshot.errors_total = errors_;
  snapshot.completion_tokens_total = tokens_;
  snapshot.routes_by_tier = by_tier_;
  snapshot.routes_by_reason = by_reason_;
  for (const auto& [name, stats] : backends_) snapshot.backends.push_back(stats);

  snapshot.latency.upper_bounds_ms = options_.latency_buckets_ms;
  snapshot.latency.cumulative_counts = bucket_counts_;
  snapshot.latency.count = requests_;
  snapshot.latency.sum_ms = latency_sum_ms_;

  snapshot.recent_requests.assign(recent_.begin(), recent_.end());
  snapshot.gpu_history.assign(gpu_.begin(), gpu_.end());
  if (!gpu_.empty()) snapshot.gpu_latest = gpu_.back();

  std::vector<double> latencies;
  std::vector<double> first_tokens;
  std::vector<double> throughput;
  for (const auto& point : recent_) {
    if (!point.ok) continue;
    latencies.push_back(point.latency_ms);
    if (point.streamed) first_tokens.push_back(point.time_to_first_token_ms);
    if (point.tokens_per_second > 0.0) throughput.push_back(point.tokens_per_second);
  }
  snapshot.latency_p50_ms = percentile(latencies, 0.50);
  snapshot.latency_p95_ms = percentile(latencies, 0.95);
  snapshot.time_to_first_token_p50_ms = percentile(first_tokens, 0.50);
  snapshot.tokens_per_second_avg =
      throughput.empty() ? 0.0
                         : std::accumulate(throughput.begin(), throughput.end(), 0.0) /
                               static_cast<double>(throughput.size());
  return snapshot;
}

}  // namespace ir
