#pragma once

#include <memory>

#include "ir/routing/backend_registry.hpp"
#include "ir/routing/routing_config.hpp"
#include "ir/routing/routing_policy.hpp"

namespace ir {

// Simple Factory: the policy chain for these settings, in the order
// pinned model -> GPU pressure -> complexity threshold -> fallback.
std::unique_ptr<RoutingPolicy> build_policy_chain(const RoutingConfig& routing,
                                                  std::shared_ptr<const BackendRegistry> registry);

}  // namespace ir
