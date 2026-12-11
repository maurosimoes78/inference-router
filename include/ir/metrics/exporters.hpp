#pragma once

#include <string>

#include <nlohmann/json_fwd.hpp>

#include "ir/domain/gpu_sample.hpp"
#include "ir/metrics/metrics_snapshot.hpp"

namespace ir {

// Exporters render a snapshot in a wire format; they hold no state.
nlohmann::json to_json(const GpuSample& sample);
nlohmann::json to_json(const MetricsSnapshot& snapshot);

// Prometheus text exposition format 0.0.4.
std::string to_prometheus(const MetricsSnapshot& snapshot);

}  // namespace ir
