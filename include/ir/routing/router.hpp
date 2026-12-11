#pragma once

#include <memory>
#include <optional>

#include "ir/complexity/complexity_estimator.hpp"
#include "ir/domain/backend.hpp"
#include "ir/routing/backend_registry.hpp"
#include "ir/routing/routing_policy.hpp"

namespace ir {

// Read side of the telemetry, so the router does not depend on how samples
// are produced (Interface Segregation).
class GpuSnapshotSource {
 public:
  virtual ~GpuSnapshotSource() = default;
  [[nodiscard]] virtual std::optional<GpuSample> latest() const = 0;
};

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
