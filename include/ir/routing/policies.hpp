#pragma once

#include <memory>
#include <vector>

#include "ir/routing/backend_registry.hpp"
#include "ir/routing/routing_policy.hpp"

namespace ir {

// Honours an explicit model/backend name sent by the client ("auto" opts out).
class PinnedModelPolicy final : public RoutingPolicy {
 public:
  explicit PinnedModelPolicy(std::shared_ptr<const BackendRegistry> registry);

 protected:
  [[nodiscard]] std::optional<RouteDecision> handle(const RoutingContext& context) const override;

 private:
  std::shared_ptr<const BackendRegistry> registry_;
};

// Protects the GPU: when VRAM or temperature crosses a limit, everything goes
// to the light tier until the pressure drops.
class GpuPressurePolicy final : public RoutingPolicy {
 public:
  GpuPressurePolicy(double max_vram_ratio, unsigned max_temperature_c);

 protected:
  [[nodiscard]] std::optional<RouteDecision> handle(const RoutingContext& context) const override;

 private:
  double max_vram_ratio_;
  unsigned max_temperature_c_;
};

// Sends prompts whose complexity reaches the threshold to the heavy tier.
class ComplexityThresholdPolicy final : public RoutingPolicy {
 public:
  explicit ComplexityThresholdPolicy(double threshold);

 protected:
  [[nodiscard]] std::optional<RouteDecision> handle(const RoutingContext& context) const override;

 private:
  double threshold_;
};

// Terminal handler: always decides.
class FallbackPolicy final : public RoutingPolicy {
 public:
  explicit FallbackPolicy(Tier tier = Tier::Light);

 protected:
  [[nodiscard]] std::optional<RouteDecision> handle(const RoutingContext& context) const override;

 private:
  Tier tier_;
};

// Builder: assembles a chain from handlers given in evaluation order.
class PolicyChainBuilder {
 public:
  PolicyChainBuilder& then(std::unique_ptr<RoutingPolicy> policy);
  [[nodiscard]] std::unique_ptr<RoutingPolicy> build();

 private:
  std::vector<std::unique_ptr<RoutingPolicy>> policies_;
};

}  // namespace ir
