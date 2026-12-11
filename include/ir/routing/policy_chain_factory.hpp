#pragma once

#include <memory>
#include <string>

#include "ir/complexity/heuristic_estimator.hpp"
#include "ir/routing/backend_registry.hpp"
#include "ir/routing/routing_policy.hpp"

namespace ir {

// Tunable routing settings (the "routing" section of the configuration).
struct RoutingConfig {
  std::string estimator = std::string(HeuristicEstimator::kName);
  double complexity_threshold = 0.30;
  bool gpu_pressure_enabled = true;
  double max_vram_ratio = 0.92;
  unsigned max_temperature_c = 85;
};

// Simple Factory: the policy chain for these settings, in the order
// pinned model -> GPU pressure -> complexity threshold -> fallback.
std::unique_ptr<RoutingPolicy> build_policy_chain(const RoutingConfig& routing,
                                                  std::shared_ptr<const BackendRegistry> registry);

}  // namespace ir
