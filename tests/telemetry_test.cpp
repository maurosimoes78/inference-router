#include <gtest/gtest.h>

#include <algorithm>
#include <cstring>
#include <set>
#include <sstream>
#include <thread>

#include "ir/config/config.hpp"
#include "ir/metrics/metrics_hub.hpp"
#include "ir/metrics/rolling_metrics.hpp"
#include "ir/telemetry/nvml_telemetry.hpp"
#include "ir/telemetry/simulated_telemetry.hpp"
#include "ir/telemetry/telemetry_factory.hpp"
#include "ir/telemetry/telemetry_sampler.hpp"

namespace ir {
namespace {

// Fake NVML driver: two devices, the second one without power readings.
struct FakeNvml {
  static inline int init_result = nvml::kSuccess;
  static inline int init_calls = 0;
  static inline int shutdown_calls = 0;
  static inline int devices[2] = {0, 1};

  static nvml::Api api() {
    nvml::Api table;
    table.init = [] {
      ++init_calls;
      return init_result;
    };
    table.shutdown = [] {
      ++shutdown_calls;
      return nvml::kSuccess;
    };
    table.device_count = [](unsigned* count) {
      *count = 2;
      return nvml::kSuccess;
    };
    table.device_handle_by_index = [](unsigned index, nvml::Device* device) {
      *device = &devices[index];
      return nvml::kSuccess;
    };
    table.device_name = [](nvml::Device device, char* name, unsigned size) {
      std::strncpy(name, index(device) == 0 ? "Fake GPU A" : "Fake GPU B", size);
      return nvml::kSuccess;
    };
    table.memory_info = [](nvml::Device device, nvml::Memory* memory) {
      memory->total = 8ULL << 30;
      memory->used = (index(device) + 1ULL) << 30;
      memory->free = memory->total - memory->used;
      return nvml::kSuccess;
    };
    table.temperature = [](nvml::Device device, int sensor, unsigned* celsius) {
      if (sensor != nvml::kTemperatureGpu) return 1;
      *celsius = 60 + static_cast<unsigned>(index(device));
      return nvml::kSuccess;
    };
    table.utilization = [](nvml::Device, nvml::Utilization* utilization) {
      utilization->gpu = 42;
      utilization->memory = 10;
      return nvml::kSuccess;
    };
    table.power_usage = [](nvml::Device device, unsigned* milliwatts) {
      if (index(device) == 1) return 3;  // NVML_ERROR_NOT_SUPPORTED
      *milliwatts = 123456;
      return nvml::kSuccess;
    };
    return table;
  }

  static int index(nvml::Device device) { return *static_cast<int*>(device); }

  static void reset() {
    init_result = nvml::kSuccess;
    init_calls = 0;
    shutdown_calls = 0;
  }
};

class NvmlTelemetryTest : public ::testing::Test {
 protected:
  void SetUp() override { FakeNvml::reset(); }
};

TEST_F(NvmlTelemetryTest, ReadsEveryDeviceAndConvertsUnits) {
  NvmlTelemetry telemetry(FakeNvml::api());
  ASSERT_EQ(telemetry.device_count(), 2U);

  const auto sample = telemetry.sample();
  EXPECT_EQ(sample.source, "nvml");
  ASSERT_EQ(sample.devices.size(), 2U);
  EXPECT_EQ(sample.devices[0].name, "Fake GPU A");
  EXPECT_EQ(sample.devices[0].memory_used_bytes, 1ULL << 30);
  EXPECT_EQ(sample.devices[0].memory_total_bytes, 8ULL << 30);
  EXPECT_EQ(sample.devices[0].temperature_c, 60U);
  EXPECT_EQ(sample.devices[0].utilization_pct, 42U);
  EXPECT_DOUBLE_EQ(sample.devices[0].power_watts, 123.456);
  EXPECT_DOUBLE_EQ(sample.devices[1].power_watts, 0.0);  // unsupported is tolerated
  EXPECT_DOUBLE_EQ(sample.max_vram_ratio(), 0.25);
  EXPECT_EQ(sample.max_temperature_c(), 61U);
}

TEST_F(NvmlTelemetryTest, InitialisesAndShutsDownExactlyOnce) {
  { NvmlTelemetry telemetry(FakeNvml::api()); }
  EXPECT_EQ(FakeNvml::init_calls, 1);
  EXPECT_EQ(FakeNvml::shutdown_calls, 1);
}

TEST_F(NvmlTelemetryTest, FailedInitThrowsWithoutShutdown) {
  FakeNvml::init_result = 9;  // NVML_ERROR_DRIVER_NOT_LOADED
  EXPECT_THROW(NvmlTelemetry{FakeNvml::api()}, TelemetryError);
  EXPECT_EQ(FakeNvml::shutdown_calls, 0);
}

TEST_F(NvmlTelemetryTest, IncompleteTableIsRejected) {
  auto api = FakeNvml::api();
  api.memory_info = nullptr;
  EXPECT_THROW(NvmlTelemetry{api}, TelemetryError);
  EXPECT_EQ(FakeNvml::init_calls, 0);
}

// Runs against the real driver when one is present, so the adapter is proven
// on hardware and not only against the fake table.
TEST(NvmlLive, ReadsRealDeviceWhenAvailable) {
  std::unique_ptr<NvmlTelemetry> telemetry;
  try {
    telemetry = NvmlTelemetry::load();
  } catch (const TelemetryError& error) {
    GTEST_SKIP() << "NVML not available: " << error.what();
  }
  ASSERT_GT(telemetry->device_count(), 0U);
  const auto sample = telemetry->sample();
  ASSERT_FALSE(sample.devices.empty());
  const auto& device = sample.devices.front();
  EXPECT_FALSE(device.name.empty());
  EXPECT_GT(device.memory_total_bytes, 0U);
  EXPECT_LE(device.memory_used_bytes, device.memory_total_bytes);
  EXPECT_GT(device.temperature_c, 0U);
  EXPECT_LT(device.temperature_c, 120U);
  EXPECT_LE(device.utilization_pct, 100U);
}

TEST(SimulatedTelemetry, ProducesPlausibleVaryingReadings) {
  SimulatedTelemetry telemetry;
  std::set<unsigned> temperatures;
  for (int i = 0; i < 50; ++i) {
    const auto sample = telemetry.sample();
    ASSERT_EQ(sample.devices.size(), 1U);
    const auto& d = sample.devices[0];
    EXPECT_LE(d.memory_used_bytes, d.memory_total_bytes);
    EXPECT_LE(d.utilization_pct, 100U);
    EXPECT_GE(d.temperature_c, 40U);
    temperatures.insert(d.temperature_c);
  }
  EXPECT_GT(temperatures.size(), 3U);
}

TEST(SimulatedTelemetry, StressedProfileCrossesDefaultPressureLimits) {
  SimulatedTelemetry telemetry(SimulatedTelemetry::Profile::stressed());
  double vram = 0.0;
  unsigned temperature = 0;
  for (int i = 0; i < 120; ++i) {
    const auto sample = telemetry.sample();
    vram = std::max(vram, sample.max_vram_ratio());
    temperature = std::max(temperature, sample.max_temperature_c());
  }
  const RoutingConfig defaults;
  EXPECT_GT(vram, defaults.max_vram_ratio);
  EXPECT_GT(temperature, defaults.max_temperature_c);
}

TEST(TelemetryFactory, BuildsEachMode) {
  std::ostringstream log;
  EXPECT_EQ(make_telemetry("mock", log)->name(), "mock");
  EXPECT_EQ(make_telemetry("mock-stress", log)->name(), "mock");
  EXPECT_TRUE(is_telemetry_mode("mock-stress"));
  EXPECT_FALSE(is_telemetry_mode("bogus"));
  EXPECT_EQ(make_telemetry("none", log)->name(), "none");
  EXPECT_TRUE(make_telemetry("none", log)->sample().devices.empty());
  const auto automatic = make_telemetry("auto", log);
  EXPECT_TRUE(automatic->name() == "nvml" || automatic->name() == "mock");
  EXPECT_THROW(make_telemetry("bogus", log), std::invalid_argument);
}

TEST(TelemetrySampler, PublishesSamplesAndCachesTheLatest) {
  auto hub = std::make_shared<MetricsHub>();
  auto metrics = std::make_shared<RollingMetrics>();
  hub->subscribe(metrics);
  TelemetrySampler sampler(std::make_unique<SimulatedTelemetry>(), hub, std::chrono::milliseconds(5));

  EXPECT_FALSE(sampler.latest());
  sampler.start();
  EXPECT_TRUE(sampler.latest());  // first reading is taken synchronously
  for (int i = 0; i < 200 && metrics->snapshot().gpu_history.size() < 3; ++i) {
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
  }
  sampler.stop();

  EXPECT_GE(metrics->snapshot().gpu_history.size(), 3U);
  ASSERT_TRUE(sampler.latest());
  EXPECT_EQ(sampler.latest()->source, "mock");
}

}  // namespace
}  // namespace ir
