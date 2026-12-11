#pragma once

#include <chrono>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <optional>
#include <thread>

#include "ir/domain/gpu_snapshot_source.hpp"
#include "ir/metrics/metrics_hub.hpp"
#include "ir/telemetry/gpu_telemetry.hpp"

namespace ir {

// Polls a GpuTelemetry on a background thread, publishes each sample to the
// MetricsHub and caches the latest one for the router. The thread is owned
// (RAII): stop() or the destructor joins it.
class TelemetrySampler final : public GpuSnapshotSource {
 public:
  TelemetrySampler(std::unique_ptr<GpuTelemetry> telemetry, std::shared_ptr<const MetricsHub> hub,
                   std::chrono::milliseconds interval);
  ~TelemetrySampler() override;

  TelemetrySampler(const TelemetrySampler&) = delete;
  TelemetrySampler& operator=(const TelemetrySampler&) = delete;

  void start();
  void stop();

  // Takes one sample synchronously. start() takes the first one this way;
  // do not call it while the background thread runs.
  void sample_once();

  [[nodiscard]] std::optional<GpuSample> latest() const override;
  [[nodiscard]] std::string_view source() const noexcept { return telemetry_->name(); }

 private:
  void run(const std::stop_token& stop);

  std::unique_ptr<GpuTelemetry> telemetry_;
  std::shared_ptr<const MetricsHub> hub_;
  std::chrono::milliseconds interval_;

  mutable std::mutex mutex_;
  std::condition_variable_any wake_;
  std::optional<GpuSample> latest_;
  std::jthread thread_;
};

}  // namespace ir
