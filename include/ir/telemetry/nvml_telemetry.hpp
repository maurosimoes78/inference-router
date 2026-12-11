#pragma once

#include <memory>
#include <string>

#include "ir/telemetry/gpu_telemetry.hpp"
#include "ir/telemetry/nvml_api.hpp"

namespace ir {

class SharedLibrary;

// Adapter from NVML to GpuTelemetry. Initialises NVML on construction and
// shuts it down on destruction (RAII); implementation hidden behind a PIMPL.
class NvmlTelemetry final : public GpuTelemetry {
 public:
  // Throws TelemetryError when the table is incomplete or nvmlInit fails.
  // `library` keeps the module that owns the function pointers alive.
  explicit NvmlTelemetry(nvml::Api api, std::shared_ptr<SharedLibrary> library = nullptr);
  ~NvmlTelemetry() override;

  NvmlTelemetry(const NvmlTelemetry&) = delete;
  NvmlTelemetry& operator=(const NvmlTelemetry&) = delete;

  [[nodiscard]] GpuSample sample() override;
  static constexpr std::string_view kName = "nvml";
  [[nodiscard]] std::string_view name() const noexcept override { return kName; }
  [[nodiscard]] unsigned device_count() const noexcept;

  // Loads the NVML library shipped with the NVIDIA driver. Throws
  // TelemetryError with the reason when it is unavailable.
  static std::unique_ptr<NvmlTelemetry> load();

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace ir
