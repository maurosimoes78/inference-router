#pragma once

#include <stdexcept>
#include <string_view>

#include "ir/domain/gpu_sample.hpp"

namespace ir {

class TelemetryError : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

// Strategy: one source of GPU readings (NVML, a simulator, nothing). The
// sampler and the router never know which one is plugged in.
class GpuTelemetry {
 public:
  virtual ~GpuTelemetry() = default;

  [[nodiscard]] virtual GpuSample sample() = 0;
  [[nodiscard]] virtual std::string_view name() const noexcept = 0;
};

}  // namespace ir
