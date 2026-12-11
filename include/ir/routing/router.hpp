#pragma once

#include <memory>
#include <optional>

#include "ir/complexity/complexity_estimator.hpp"
#include "ir/domain/backend.hpp"
#include "ir/domain/gpu_snapshot_source.hpp"
#include "ir/routing/backend_registry.hpp"
#include "ir/routing/routing_policy.hpp"

namespace ir {

struct RoutedRequest {
  Backend backend;
  RouteDecision decision;
  double complexity = 0.0;
};

// Facade over estimator, policy chain, registry and telemetry.
class Router {
 public:
  Router(std::shared_ptr<const ComplexityEstimator> estimator,
         std::unique_ptr<RoutingPolicy> chain,
         std::shared_ptr<const BackendRegistry> registry,
         std::shared_ptr<const GpuSnapshotSource> gpu = nullptr);

  [[nodiscard]] RoutedRequest route(const ChatRequest& request) const;

 private:
  std::shared_ptr<const ComplexityEstimator> estimator_;
  std::unique_ptr<RoutingPolicy> chain_;
  std::shared_ptr<const BackendRegistry> registry_;
  std::shared_ptr<const GpuSnapshotSource> gpu_;
};

}  // namespace ir
