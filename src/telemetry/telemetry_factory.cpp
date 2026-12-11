#include "ir/telemetry/telemetry_factory.hpp"

#include <algorithm>
#include <iterator>
#include <string>

#include "ir/telemetry/null_telemetry.hpp"
#include "ir/telemetry/nvml_telemetry.hpp"
#include "ir/telemetry/simulated_telemetry.hpp"

namespace ir {

namespace {

std::unique_ptr<GpuTelemetry> nvml_or_simulated(std::ostream& log) {
  try {
    return NvmlTelemetry::load();
  } catch (const TelemetryError& error) {
    log << "telemetry: NVML unavailable (" << error.what() << "), using simulated GPU\n";
    return std::make_unique<SimulatedTelemetry>();
  }
}

// One row per mode: the name used in the configuration and its maker. The
// same table drives make_telemetry, is_telemetry_mode and the help text.
struct Mode {
  std::string_view name;
  std::unique_ptr<GpuTelemetry> (*make)(std::ostream& log);
};

constexpr std::string_view kAuto = "auto";
constexpr std::string_view kStress = "mock-stress";

constexpr Mode kModes[] = {
    {kAuto, nvml_or_simulated},
    {NvmlTelemetry::kName,
     [](std::ostream&) -> std::unique_ptr<GpuTelemetry> { return NvmlTelemetry::load(); }},
    {SimulatedTelemetry::kName,
     [](std::ostream&) -> std::unique_ptr<GpuTelemetry> {
       return std::make_unique<SimulatedTelemetry>();
     }},
    {kStress,
     [](std::ostream&) -> std::unique_ptr<GpuTelemetry> {
       return std::make_unique<SimulatedTelemetry>(SimulatedTelemetry::Profile::stressed());
     }},
    {NullTelemetry::kName,
     [](std::ostream&) -> std::unique_ptr<GpuTelemetry> { return std::make_unique<NullTelemetry>(); }},
};

}  // namespace

std::unique_ptr<GpuTelemetry> make_telemetry(std::string_view mode, std::ostream& log) {
  for (const auto& entry : kModes) {
    if (entry.name == mode) return entry.make(log);
  }
  throw std::invalid_argument("unknown telemetry mode: " + std::string(mode));
}

bool is_telemetry_mode(std::string_view mode) noexcept {
  return std::any_of(std::begin(kModes), std::end(kModes),
                     [mode](const Mode& entry) { return entry.name == mode; });
}

std::string telemetry_modes_text(std::string_view separator) {
  std::string text;
  for (const auto& entry : kModes) {
    if (!text.empty()) text += separator;
    text += entry.name;
  }
  return text;
}

}  // namespace ir
