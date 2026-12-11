#pragma once

#include <string>

#include "ir/complexity/heuristic_estimator.hpp"

namespace ir {

// Tunable routing settings (the "routing" section of the configuration).
struct RoutingConfig {
  std::string estimator = std::string(HeuristicEstimator::kName);
  double complexity_threshold = 0.30;
  bool gpu_pressure_enabled = true;
  double max_vram_ratio = 0.92;
  unsigned max_temperature_c = 85;
};

}  // namespace ir
