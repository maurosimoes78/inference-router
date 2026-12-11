#include "ir/telemetry/telemetry_sampler.hpp"

#include <stdexcept>

namespace ir {

TelemetrySampler::TelemetrySampler(std::unique_ptr<GpuTelemetry> telemetry,
                                   std::shared_ptr<const MetricsHub> hub,
                                   std::chrono::milliseconds interval)
    : telemetry_(std::move(telemetry)), hub_(std::move(hub)), interval_(interval) {
  if (!telemetry_ || !hub_) throw std::invalid_argument("sampler requires telemetry and a hub");
}

TelemetrySampler::~TelemetrySampler() { stop(); }

void TelemetrySampler::start() {
  if (thread_.joinable()) return;
  sample_once();  // the router has a reading before the first interval
  thread_ = std::jthread([this](const std::stop_token& stop) { run(stop); });
}

void TelemetrySampler::stop() {
  if (!thread_.joinable()) return;
  thread_.request_stop();
  wake_.notify_all();
  thread_.join();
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
  try {
    hub_->publish(sample);
  } catch (const std::exception&) {
    // An observer failure must not end the sampling thread.
  }
}

std::optional<GpuSample> TelemetrySampler::latest() const {
  const std::lock_guard lock(mutex_);
  return latest_;
}

void TelemetrySampler::run(const std::stop_token& stop) {
  while (!stop.stop_requested()) {
    {
      std::unique_lock lock(mutex_);
      if (wake_.wait_for(lock, stop, interval_, [] { return false; })) break;
    }
    if (!stop.stop_requested()) sample_once();
  }
}

}  // namespace ir
