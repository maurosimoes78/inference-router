#include <gtest/gtest.h>

#include <algorithm>
#include <sstream>

#include <nlohmann/json.hpp>

#include "ir/metrics/exporters.hpp"
#include "ir/metrics/log_observer.hpp"
#include "ir/metrics/metrics_hub.hpp"
#include "ir/metrics/rolling_metrics.hpp"
#include "test_support.hpp"

namespace ir {
namespace {

RequestRecord record(const std::string& backend, Tier tier, double latency_ms, int status = 200,
                     std::uint64_t tokens = 10, double tps = 50.0) {
  RequestRecord r;
  r.finished_at = std::chrono::system_clock::now();
  r.backend = backend;
  r.tier = tier;
  r.reason = "complexity 0.10 < 0.45";
  r.status = status;
  r.latency_ms = latency_ms;
  r.completion_tokens = tokens;
  r.tokens_per_second = tps;
  r.streamed = true;
  r.time_to_first_token_ms = latency_ms / 4;
  return r;
}

class CountingObserver final : public MetricsObserver {
 public:
  void on_request(const RequestRecord&) override { ++requests; }
  void on_gpu_sample(const GpuSample&) override { ++samples; }
  int requests = 0;
  int samples = 0;
};

TEST(Percentile, InterpolatesBetweenRanks) {
  EXPECT_DOUBLE_EQ(percentile({}, 0.5), 0.0);
  EXPECT_DOUBLE_EQ(percentile({3, 1, 2}, 0.5), 2.0);
  EXPECT_DOUBLE_EQ(percentile({1, 2, 3, 4}, 0.5), 2.5);
  EXPECT_DOUBLE_EQ(percentile({1, 2, 3, 4}, 1.0), 4.0);
}

TEST(ReasonKind, StripsDetails) {
  EXPECT_EQ(reason_kind("complexity 0.71 >= 0.45"), "complexity");
  EXPECT_EQ(reason_kind("gpu-pressure (vram 95%, 70 C)"), "gpu-pressure");
  EXPECT_EQ(reason_kind("pinned"), "pinned");
}

TEST(MetricsHub, FansOutToEveryObserver) {
  MetricsHub hub;
  auto first = std::make_shared<CountingObserver>();
  auto second = std::make_shared<CountingObserver>();
  hub.subscribe(first);
  hub.subscribe(second);

  hub.publish(record("a", Tier::Light, 10));
  hub.publish(test::gpu(0.5, 50));

  EXPECT_EQ(first->requests, 1);
  EXPECT_EQ(second->requests, 1);
  EXPECT_EQ(first->samples, 1);
  EXPECT_THROW(hub.subscribe(nullptr), std::invalid_argument);
}

TEST(RollingMetrics, AggregatesTotalsPerBackendAndTier) {
  RollingMetrics metrics;
  metrics.on_request(record("small", Tier::Light, 100));
  metrics.on_request(record("small", Tier::Light, 300, 502, 0, 0));
  metrics.on_request(record("big", Tier::Heavy, 200));

  const auto s = metrics.snapshot();
  EXPECT_EQ(s.requests_total, 3U);
  EXPECT_EQ(s.errors_total, 1U);
  EXPECT_EQ(s.completion_tokens_total, 20U);
  EXPECT_EQ(s.routes_by_tier.at("light"), 2U);
  EXPECT_EQ(s.routes_by_tier.at("heavy"), 1U);
  EXPECT_EQ(s.routes_by_reason.at("complexity"), 3U);
  ASSERT_EQ(s.backends.size(), 2U);
  EXPECT_EQ(s.backends[1].name, "small");
  EXPECT_EQ(s.backends[1].errors, 1U);

  // Window statistics ignore failed requests.
  EXPECT_DOUBLE_EQ(s.latency_p50_ms, 150.0);
  EXPECT_DOUBLE_EQ(s.tokens_per_second_avg, 50.0);
}

TEST(RollingMetrics, BuildsCumulativeHistogram) {
  RollingMetrics metrics(RollingMetrics::Options{10, 10, {100, 10, 1000}});
  for (double latency : {5.0, 50.0, 500.0, 5000.0}) metrics.on_request(record("a", Tier::Light, latency));
  const auto h = metrics.snapshot().latency;
  EXPECT_EQ(h.upper_bounds_ms, (std::vector<double>{10, 100, 1000}));
  EXPECT_EQ(h.cumulative_counts, (std::vector<std::uint64_t>{1, 2, 3}));
  EXPECT_EQ(h.count, 4U);
  EXPECT_DOUBLE_EQ(h.sum_ms, 5555.0);
}

TEST(RollingMetrics, BoundsHistories) {
  RollingMetrics metrics(RollingMetrics::Options{3, 2, {100}});
  for (int i = 0; i < 10; ++i) {
    metrics.on_request(record("a", Tier::Light, i));
    metrics.on_gpu_sample(test::gpu(0.1 * i, 40));
  }
  const auto s = metrics.snapshot();
  EXPECT_EQ(s.recent_requests.size(), 3U);
  EXPECT_DOUBLE_EQ(s.recent_requests.back().latency_ms, 9.0);
  EXPECT_EQ(s.gpu_history.size(), 2U);
  ASSERT_TRUE(s.gpu_latest);
  EXPECT_NEAR(s.gpu_latest->max_vram_ratio(), 0.9, 1e-9);
  EXPECT_EQ(s.requests_total, 10U);
}

TEST(Exporters, JsonSnapshotHasDashboardFields) {
  RollingMetrics metrics;
  metrics.on_request(record("small", Tier::Light, 100));
  metrics.on_gpu_sample(test::gpu(0.5, 60));
  const auto json = to_json(metrics.snapshot());
  for (const char* key : {"requests_total", "latency_p95_ms", "tokens_per_second_avg", "backends",
                          "recent_requests", "gpu_history", "gpu_latest", "routes_by_tier"}) {
    EXPECT_TRUE(json.contains(key)) << key;
  }
  EXPECT_EQ(json["gpu_latest"]["devices"][0]["temperature_c"], 60);
  EXPECT_EQ(json["recent_requests"][0]["tier"], "light");
}

TEST(Exporters, PrometheusTextFormat) {
  RollingMetrics metrics(RollingMetrics::Options{10, 10, {100, 1000}});
  metrics.on_request(record("sm\"all", Tier::Light, 150));
  metrics.on_gpu_sample(test::gpu(0.5, 60));
  const auto text = to_prometheus(metrics.snapshot());

  EXPECT_NE(text.find("# TYPE ir_requests_total counter"), std::string::npos);
  const std::string escaped = "ir_requests_total{backend=\"sm\\\"all\",tier=\"light\"} 1";
  EXPECT_NE(text.find(escaped), std::string::npos) << text;
  EXPECT_NE(text.find(R"(ir_request_latency_ms_bucket{le="100"} 0)"), std::string::npos);
  EXPECT_NE(text.find(R"(ir_request_latency_ms_bucket{le="1000"} 1)"), std::string::npos);
  EXPECT_NE(text.find(R"(ir_request_latency_ms_bucket{le="+Inf"} 1)"), std::string::npos);
  EXPECT_NE(text.find("ir_request_latency_ms_count 1"), std::string::npos);
  EXPECT_NE(text.find(R"(ir_gpu_temperature_celsius{gpu="0",name="test",source="test"} 60)"),
            std::string::npos);
}

TEST(Exporters, PrometheusOmitsGpuFamiliesWithoutSamples) {
  RollingMetrics metrics;
  EXPECT_EQ(to_prometheus(metrics.snapshot()).find("ir_gpu_"), std::string::npos);
}

TEST(LogObserver, WritesOneLinePerRequest) {
  std::ostringstream out;
  LogObserver log(out);
  log.on_request(record("small", Tier::Light, 12.5));
  const std::string text = out.str();
  EXPECT_NE(text.find("small"), std::string::npos);
  EXPECT_EQ(std::count(text.begin(), text.end(), '\n'), 1);
}

}  // namespace
}  // namespace ir
