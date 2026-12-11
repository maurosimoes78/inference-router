#pragma once

#include <memory>
#include <ostream>
#include <string_view>

#include "ir/telemetry/gpu_telemetry.hpp"

namespace ir {

// Factory Method for the telemetry strategy:
//   "nvml" -> NVML or throw, "mock" -> simulator, "none" -> Null Object,
//   "auto" -> NVML when available, otherwise the simulator (logged to `log`).
std::unique_ptr<GpuTelemetry> make_telemetry(std::string_view mode, std::ostream& log);

}  // namespace ir
