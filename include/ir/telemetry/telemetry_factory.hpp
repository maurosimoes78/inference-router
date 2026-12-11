#pragma once

#include <array>
#include <memory>
#include <string>
#include <ostream>
#include <string_view>

#include "ir/telemetry/gpu_telemetry.hpp"

namespace ir {

// Every mode accepted by make_telemetry, for validation and help texts.
inline constexpr std::array<std::string_view, 5> kTelemetryModes = {"auto", "nvml", "mock",
                                                                    "mock-stress", "none"};

// Factory Method for the telemetry strategy:
//   "nvml" -> NVML or throw, "mock" -> simulator, "mock-stress" -> simulator
//   that crosses the pressure limits, "none" -> Null Object,
//   "auto" -> NVML when available, otherwise the simulator (logged to `log`).
std::unique_ptr<GpuTelemetry> make_telemetry(std::string_view mode, std::ostream& log);

[[nodiscard]] bool is_telemetry_mode(std::string_view mode) noexcept;

// "auto | nvml | mock | mock-stress | none"
[[nodiscard]] std::string telemetry_modes_text(std::string_view separator = " | ");

}  // namespace ir
