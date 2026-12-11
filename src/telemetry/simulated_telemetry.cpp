#include <algorithm>
#include <cmath>
#include <string>

#include "ir/telemetry/null_telemetry.hpp"
#include "ir/telemetry/simulated_telemetry.hpp"

namespace ir {

GpuSample NullTelemetry::sample() {
  return GpuSample{std::chrono::system_clock::now(), std::string(name()), {}};
}

SimulatedTelemetry::SimulatedTelemetry() : SimulatedTelemetry(Profile{}) {}

SimulatedTelemetry::SimulatedTelemetry(Profile profile) : profile_(profile) {}

GpuSample SimulatedTelemetry::sample() {
  const double t = static_cast<double>(tick_++);
  const double memory_ratio =
      std::clamp(profile_.base_memory_ratio + profile_.memory_swing * std::sin(t / 15.0), 0.0, 1.0);
  const double load = 0.5 + 0.45 * std::sin(t / 7.0);

  GpuDeviceSample device;
  device.index = 0;
  device.name = std::string(profile_.device_name);
  device.memory_total_bytes = profile_.memory_total_bytes;
  device.memory_used_bytes =
      static_cast<std::uint64_t>(memory_ratio * static_cast<double>(profile_.memory_total_bytes));
  device.temperature_c =
      profile_.base_temperature_c +
      static_cast<unsigned>(std::lround(static_cast<double>(profile_.temperature_swing_c) * load));
  device.utilization_pct = static_cast<unsigned>(std::lround(100.0 * load));
  device.power_watts = profile_.base_power_watts + 110.0 * load;

  return GpuSample{std::chrono::system_clock::now(), std::string(name()), {device}};
}

}  // namespace ir
