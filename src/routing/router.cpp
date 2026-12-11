#include "ir/routing/router.hpp"

#include <stdexcept>

namespace ir {

Router::Router(std::shared_ptr<const ComplexityEstimator> estimator,
               std::unique_ptr<RoutingPolicy> chain,
               std::shared_ptr<const BackendRegistry> registry,
               std::shared_ptr<const GpuSnapshotSource> gpu)
    : estimator_(std::move(estimator)),
      chain_(std::move(chain)),
      registry_(std::move(registry)),
      gpu_(std::move(gpu)) {
  if (!estimator_ || !chain_ || !registry_) {
    throw std::invalid_argument("router requires an estimator, a policy chain and a registry");
  }
}

RoutedRequest Router::route(const ChatRequest& request) const {
  const double complexity = estimator_->estimate(request);
  const RoutingContext context{request, complexity, gpu_ ? gpu_->latest() : std::nullopt};
  RouteDecision decision = chain_->route(context);

  std::optional<Backend> backend;
  if (decision.pinned_backend) backend = registry_->pick_pinned(*decision.pinned_backend);
  if (!backend) backend = registry_->pick(decision.tier);

  return RoutedRequest{*backend, std::move(decision), complexity};
}

}  // namespace ir
