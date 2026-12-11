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

// Null Object: reports no devices, for hosts without a GPU.
class NullTelemetry final : public GpuTelemetry {
 public:
  [[nodiscard]] GpuSample sample() override;
  [[nodiscard]] std::string_view name() const noexcept override { return "none"; }
};

// Deterministic simulated GPU, so the dashboard and the GPU-pressure policy
// can be exercised on machines without an NVIDIA card.
class MockTelemetry final : public GpuTelemetry {
 public:
  struct Profile {
    std::string_view device_name = "Simulated GPU";
    std::uint64_t memory_total_bytes = 16ULL << 30;
    double base_memory_ratio = 0.45;
    double memory_swing = 0.20;       // amplitude of the VRAM wave
    unsigned base_temperature_c = 52;
    unsigned temperature_swing_c = 14;
    double base_power_watts = 70.0;

    // A GPU that periodically crosses the default pressure limits
    // (VRAM > 92 %, temperature > 85 C), to demo the GPU-pressure policy.
    static Profile stressed() { return {"Simulated GPU (stressed)", 16ULL << 30, 0.80, 0.18, 70, 22, 150.0}; }
  };

  MockTelemetry();
  explicit MockTelemetry(Profile profile);

  [[nodiscard]] GpuSample sample() override;
  [[nodiscard]] std::string_view name() const noexcept override { return "mock"; }

 private:
  Profile profile_;
  std::uint64_t tick_ = 0;
};

}  // namespace ir
