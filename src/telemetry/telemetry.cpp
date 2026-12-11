#include <algorithm>
#include <cmath>
#include <string>

#include "ir/telemetry/gpu_telemetry.hpp"
#include "ir/telemetry/nvml_telemetry.hpp"
#include "ir/telemetry/telemetry_factory.hpp"
#include "ir/telemetry/telemetry_sampler.hpp"

namespace ir {

GpuSample NullTelemetry::sample() {
  return GpuSample{std::chrono::system_clock::now(), "none", {}};
}

MockTelemetry::MockTelemetry() : MockTelemetry(Profile{}) {}

MockTelemetry::MockTelemetry(Profile profile) : profile_(profile) {}

GpuSample MockTelemetry::sample() {
  const double t = static_cast<double>(tick_++);
  const double memory_ratio =
      std::clamp(profile_.base_memory_ratio + 0.20 * std::sin(t / 15.0), 0.0, 1.0);
  const double load = 0.5 + 0.45 * std::sin(t / 7.0);

  GpuDeviceSample device;
  device.index = 0;
  device.name = std::string(profile_.device_name);
  device.memory_total_bytes = profile_.memory_total_bytes;
  device.memory_used_bytes =
      static_cast<std::uint64_t>(memory_ratio * static_cast<double>(profile_.memory_total_bytes));
  device.temperature_c = profile_.base_temperature_c + static_cast<unsigned>(std::lround(14.0 * load));
  device.utilization_pct = static_cast<unsigned>(std::lround(100.0 * load));
  device.power_watts = profile_.base_power_watts + 110.0 * load;

  return GpuSample{std::chrono::system_clock::now(), "mock", {device}};
}

std::unique_ptr<GpuTelemetry> make_telemetry(std::string_view mode, std::ostream& log) {
  if (mode == "nvml") return NvmlTelemetry::load();
  if (mode == "mock") return std::make_unique<MockTelemetry>();
  if (mode == "none") return std::make_unique<NullTelemetry>();
  if (mode == "auto") {
    try {
      return NvmlTelemetry::load();
    } catch (const TelemetryError& error) {
      log << "telemetry: NVML unavailable (" << error.what() << "), using simulated GPU\n";
      return std::make_unique<MockTelemetry>();
    }
  }
  throw std::invalid_argument("unknown telemetry mode: " + std::string(mode));
}

TelemetrySampler::TelemetrySampler(std::unique_ptr<GpuTelemetry> telemetry,
                                   std::shared_ptr<const MetricsHub> hub,
                                   std::chrono::milliseconds interval)
    : telemetry_(std::move(telemetry)), hub_(std::move(hub)), interval_(interval) {
  if (!telemetry_ || !hub_) throw std::invalid_argument("sampler requires telemetry and a hub");
}

TelemetrySampler::~TelemetrySampler() { stop(); }

void TelemetrySampler::start() {
  if (worker_.joinable()) return;
  worker_ = std::jthread([this](const std::stop_token& stop) { run(stop); });
}

void TelemetrySampler::stop() {
  if (!worker_.joinable()) return;
  worker_.request_stop();
  wake_.notify_all();
  worker_.join();
}

void TelemetrySampler::sample_once() {
  GpuSample sample;
  try {
    sample = telemetry_->sample();
  } catch (const std::exception&) {
    return;  // A transient driver error must not kill the sampler.
  }
  {
    const std::lock_guard lock(mutex_);
    latest_ = sample;
  }
  hub_->publish(sample);
}

std::optional<GpuSample> TelemetrySampler::latest() const {
  const std::lock_guard lock(mutex_);
  return latest_;
}

void TelemetrySampler::run(const std::stop_token& stop) {
  while (!stop.stop_requested()) {
    sample_once();
    std::unique_lock lock(mutex_);
    wake_.wait_for(lock, stop, interval_, [] { return false; });
  }
}

}  // namespace ir
