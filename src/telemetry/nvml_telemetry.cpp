#include "ir/telemetry/nvml_telemetry.hpp"

#include <array>
#include <cstdlib>
#include <vector>

#include "ir/telemetry/shared_library.hpp"

namespace ir {
namespace {

std::vector<std::string> nvml_candidates() {
#if defined(_WIN32)
  std::vector<std::string> paths{"nvml.dll"};
  if (const char* program_files = std::getenv("ProgramFiles")) {
    paths.push_back(std::string(program_files) + "\\NVIDIA Corporation\\NVSMI\\nvml.dll");
  }
  return paths;
#else
  return {"libnvidia-ml.so.1", "libnvidia-ml.so"};
#endif
}

nvml::Api resolve_api(const SharedLibrary& library) {
  nvml::Api api;
  library.resolve("nvmlInit_v2", api.init);
  library.resolve("nvmlShutdown", api.shutdown);
  library.resolve("nvmlDeviceGetCount_v2", api.device_count);
  library.resolve("nvmlDeviceGetHandleByIndex_v2", api.device_handle_by_index);
  library.resolve("nvmlDeviceGetName", api.device_name);
  library.resolve("nvmlDeviceGetMemoryInfo", api.memory_info);
  library.resolve("nvmlDeviceGetTemperature", api.temperature);
  library.resolve("nvmlDeviceGetUtilizationRates", api.utilization);
  library.resolve("nvmlDeviceGetPowerUsage", api.power_usage);
  return api;
}

}  // namespace

struct NvmlTelemetry::Impl {
  nvml::Api api;
  std::shared_ptr<SharedLibrary> library;
  std::vector<std::pair<unsigned, nvml::Device>> devices;
  std::vector<std::string> names;

  Impl(nvml::Api table, std::shared_ptr<SharedLibrary> owner)
      : api(table), library(std::move(owner)) {
    if (!api.complete()) throw TelemetryError("NVML function table is incomplete");
    if (const auto status = api.init(); status != nvml::kSuccess) {
      throw TelemetryError("nvmlInit failed with code " + std::to_string(status));
    }
    unsigned count = 0;
    if (api.device_count(&count) != nvml::kSuccess) count = 0;
    for (unsigned index = 0; index < count; ++index) {
      nvml::Device handle = nullptr;
      if (api.device_handle_by_index(index, &handle) != nvml::kSuccess) continue;
      std::array<char, nvml::kDeviceNameBufferSize> name{};
      if (api.device_name(handle, name.data(), static_cast<unsigned>(name.size())) !=
          nvml::kSuccess) {
        name[0] = '\0';
      }
      devices.emplace_back(index, handle);
      names.emplace_back(name.data());
    }
  }

  ~Impl() { api.shutdown(); }

  Impl(const Impl&) = delete;
  Impl& operator=(const Impl&) = delete;

  [[nodiscard]] GpuDeviceSample read(std::size_t slot) const {
    const auto [index, handle] = devices[slot];
    GpuDeviceSample device;
    device.index = index;
    device.name = names[slot];

    nvml::Memory memory{};
    if (api.memory_info(handle, &memory) == nvml::kSuccess) {
      device.memory_used_bytes = memory.used;
      device.memory_total_bytes = memory.total;
    }
    unsigned temperature = 0;
    if (api.temperature(handle, nvml::kTemperatureGpu, &temperature) == nvml::kSuccess) {
      device.temperature_c = temperature;
    }
    nvml::Utilization utilization{};
    if (api.utilization(handle, &utilization) == nvml::kSuccess) {
      device.utilization_pct = utilization.gpu;
    }
    unsigned milliwatts = 0;
    if (api.power_usage && api.power_usage(handle, &milliwatts) == nvml::kSuccess) {
      device.power_watts = static_cast<double>(milliwatts) / 1000.0;
    }
    return device;
  }
};

NvmlTelemetry::NvmlTelemetry(nvml::Api api, std::shared_ptr<SharedLibrary> library)
    : impl_(std::make_unique<Impl>(api, std::move(library))) {}

NvmlTelemetry::~NvmlTelemetry() = default;

unsigned NvmlTelemetry::device_count() const noexcept {
  return static_cast<unsigned>(impl_->devices.size());
}

GpuSample NvmlTelemetry::sample() {
  GpuSample sample;
  sample.at = std::chrono::system_clock::now();
  sample.source = std::string(name());
  for (std::size_t slot = 0; slot < impl_->devices.size(); ++slot) {
    sample.devices.push_back(impl_->read(slot));
  }
  return sample;
}

std::unique_ptr<NvmlTelemetry> NvmlTelemetry::load() {
  for (const auto& path : nvml_candidates()) {
    auto library = std::make_shared<SharedLibrary>(path);
    if (!library->loaded()) continue;
    const auto api = resolve_api(*library);
    if (!api.complete()) throw TelemetryError(path + " does not export the expected symbols");
    return std::make_unique<NvmlTelemetry>(api, std::move(library));
  }
  throw TelemetryError("NVML library not found (no NVIDIA driver installed?)");
}

}  // namespace ir
