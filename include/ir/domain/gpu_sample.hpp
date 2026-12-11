#pragma once

#include <chrono>
#include <cstdint>
#include <string>
#include <vector>

namespace ir {

struct GpuDeviceSample {
  unsigned index = 0;
  std::string name;
  std::uint64_t memory_used_bytes = 0;
  std::uint64_t memory_total_bytes = 0;
  unsigned temperature_c = 0;
  unsigned utilization_pct = 0;
  double power_watts = 0.0;
};

// One reading of every device, taken at the same instant.
struct GpuSample {
  std::chrono::system_clock::time_point at{};
  std::string source;  // "nvml", "mock", "none"
  std::vector<GpuDeviceSample> devices;

  // Highest VRAM occupancy across devices, in [0, 1].
  [[nodiscard]] double max_vram_ratio() const noexcept;
  [[nodiscard]] unsigned max_temperature_c() const noexcept;
};

}  // namespace ir
