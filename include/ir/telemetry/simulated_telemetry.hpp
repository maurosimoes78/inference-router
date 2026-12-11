#pragma once

#include <cstdint>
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

// Deterministic simulated GPU, so the dashboard and the GPU-pressure policy
// can be exercised on machines without an NVIDIA card.
class SimulatedTelemetry final : public GpuTelemetry {
 public:
  struct Profile {
    std::string_view device_name = "Simulated GPU";
    static constexpr std::uint64_t kSixteenGiB = 16ULL << 30;

    std::uint64_t memory_total_bytes = kSixteenGiB;
    double base_memory_ratio = 0.45;
    double memory_swing = 0.20;       // amplitude of the VRAM wave
    unsigned base_temperature_c = 52;
    unsigned temperature_swing_c = 14;
    double base_power_watts = 70.0;

    // A GPU that periodically crosses the default pressure limits, to demo the
    // GPU-pressure policy (a test checks it against RoutingConfig's defaults).
    static Profile stressed() { return {"Simulated GPU (stressed)", kSixteenGiB, 0.80, 0.18, 70, 22, 150.0}; }
  };

  SimulatedTelemetry();
  explicit SimulatedTelemetry(Profile profile);

  [[nodiscard]] GpuSample sample() override;
  static constexpr std::string_view kName = "mock";
  [[nodiscard]] std::string_view name() const noexcept override { return kName; }

 private:
  Profile profile_;
  std::uint64_t tick_ = 0;
};

}  // namespace ir
