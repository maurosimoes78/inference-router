#include "ir/routing/policy_chain_factory.hpp"

#include "ir/routing/policies.hpp"

namespace ir {

std::unique_ptr<RoutingPolicy> build_policy_chain(const RoutingConfig& routing,
                                                  std::shared_ptr<const BackendRegistry> registry) {
  PolicyChainBuilder builder;
  builder.then(std::make_unique<PinnedModelPolicy>(std::move(registry)));
  if (routing.gpu_pressure_enabled) {
    builder.then(
        std::make_unique<GpuPressurePolicy>(routing.max_vram_ratio, routing.max_temperature_c));
  }
  builder.then(std::make_unique<ComplexityThresholdPolicy>(routing.complexity_threshold));
  builder.then(std::make_unique<FallbackPolicy>(Tier::Light));
  return builder.build();
}

}  // namespace ir
