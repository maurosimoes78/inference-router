#include "ir/telemetry/telemetry_factory.hpp"

#include <algorithm>
#include <string>

#include "ir/telemetry/nvml_telemetry.hpp"
#include "ir/telemetry/simulated_telemetry.hpp"

namespace ir {

std::unique_ptr<GpuTelemetry> make_telemetry(std::string_view mode, std::ostream& log) {
  if (mode == "nvml") return NvmlTelemetry::load();
  if (mode == "mock") return std::make_unique<SimulatedTelemetry>();
  if (mode == "mock-stress") return std::make_unique<SimulatedTelemetry>(SimulatedTelemetry::Profile::stressed());
  if (mode == "none") return std::make_unique<NullTelemetry>();
  if (mode == "auto") {
    try {
      return NvmlTelemetry::load();
    } catch (const TelemetryError& error) {
      log << "telemetry: NVML unavailable (" << error.what() << "), using simulated GPU\n";
      return std::make_unique<SimulatedTelemetry>();
    }
  }
  throw std::invalid_argument("unknown telemetry mode: " + std::string(mode));
}

bool is_telemetry_mode(std::string_view mode) noexcept {
  return std::find(kTelemetryModes.begin(), kTelemetryModes.end(), mode) != kTelemetryModes.end();
}

std::string telemetry_modes_text(std::string_view separator) {
  std::string text;
  for (const auto mode : kTelemetryModes) {
    if (!text.empty()) text += separator;
    text += mode;
  }
  return text;
}

}  // namespace ir
