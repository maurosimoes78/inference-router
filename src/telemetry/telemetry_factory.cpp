#include "ir/telemetry/telemetry_factory.hpp"

#include <string>

#include "ir/telemetry/nvml_telemetry.hpp"

namespace ir {

std::unique_ptr<GpuTelemetry> make_telemetry(std::string_view mode, std::ostream& log) {
  if (mode == "nvml") return NvmlTelemetry::load();
  if (mode == "mock") return std::make_unique<MockTelemetry>();
  if (mode == "mock-stress") return std::make_unique<MockTelemetry>(MockTelemetry::Profile::stressed());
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

bool is_telemetry_mode(std::string_view mode) noexcept {
  return mode == "auto" || mode == "nvml" || mode == "mock" || mode == "mock-stress" ||
         mode == "none";
}

}  // namespace ir
