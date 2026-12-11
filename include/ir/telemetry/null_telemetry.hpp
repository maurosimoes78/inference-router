#pragma once

#include <string_view>

#include "ir/telemetry/gpu_telemetry.hpp"

namespace ir {

// Null Object: reports no devices, for hosts without a GPU.
class NullTelemetry final : public GpuTelemetry {
 public:
  [[nodiscard]] GpuSample sample() override;
  static constexpr std::string_view kName = "none";
  [[nodiscard]] std::string_view name() const noexcept override { return kName; }
};

}  // namespace ir
