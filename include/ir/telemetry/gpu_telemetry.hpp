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
    unsigned base_temperature_c = 52;
    double base_power_watts = 70.0;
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
