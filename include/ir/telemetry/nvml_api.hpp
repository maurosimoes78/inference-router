#pragma once

#include <cstdint>

namespace ir::nvml {

// Minimal, ABI-compatible subset of the NVML C API. Declaring it here instead
// of including nvml.h lets the project build on machines without the CUDA
// toolkit; the library itself is loaded at run time.
using Return = int;
using Device = void*;

inline constexpr Return kSuccess = 0;
inline constexpr int kTemperatureGpu = 0;
inline constexpr unsigned kDeviceNameBufferSize = 96;

struct Memory {
  unsigned long long total;
  unsigned long long free;
  unsigned long long used;
};

struct Utilization {
  unsigned int gpu;
  unsigned int memory;
};

// Function table resolved from the shared library, or filled with fakes in
// tests. Every entry is required except power_usage.
struct Api {
  Return (*init)() = nullptr;
  Return (*shutdown)() = nullptr;
  Return (*device_count)(unsigned int*) = nullptr;
  Return (*device_handle_by_index)(unsigned int, Device*) = nullptr;
  Return (*device_name)(Device, char*, unsigned int) = nullptr;
  Return (*memory_info)(Device, Memory*) = nullptr;
  Return (*temperature)(Device, int, unsigned int*) = nullptr;
  Return (*utilization)(Device, Utilization*) = nullptr;
  Return (*power_usage)(Device, unsigned int*) = nullptr;  // milliwatts

  [[nodiscard]] bool complete() const noexcept {
    return init && shutdown && device_count && device_handle_by_index && device_name &&
           memory_info && temperature && utilization;
  }
};

}  // namespace ir::nvml
