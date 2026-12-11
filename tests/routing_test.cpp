#include <gtest/gtest.h>

#include "ir/complexity/length_estimator.hpp"
#include "ir/config/config.hpp"
#include "ir/routing/policies.hpp"
#include "ir/routing/router.hpp"
#include "test_support.hpp"

namespace ir {
namespace {

using test::gpu;
using test::user_prompt;

std::shared_ptr<const BackendRegistry> two_tiers() {
  return std::make_shared<const BackendRegistry>(std::vector<Backend>{
      {"small", Tier::Light, "http://127.0.0.1:1", "small-model"},
      {"big", Tier::Heavy, "http://127.0.0.1:2", "big-model"}});
}

class FixedGpu final : public GpuSnapshotSource {
 public:
  explicit FixedGpu(std::optional<GpuSample> sample) : sample_(std::move(sample)) {}
  [[nodiscard]] std::optional<GpuSample> latest() const override { return sample_; }

 private:
  std::optional<GpuSample> sample_;
};

// A policy that records whether it was consulted, to check chain order.
class SpyPolicy final : public RoutingPolicy {
 public:
  explicit SpyPolicy(int& calls) : calls_(calls) {}

 protected:
  [[nodiscard]] std::optional<RouteDecision> handle(const RoutingContext&) const override {
    ++calls_;
    return std::nullopt;
  }

 private:
  int& calls_;
};

TEST(BackendRegistry, RejectsEmptyConfiguration) {
  EXPECT_THROW(BackendRegistry({}), std::invalid_argument);
}

TEST(BackendRegistry, FindsByNameOrModel) {
  const auto registry = two_tiers();
  EXPECT_EQ(registry->find("big")->name, "big");
  EXPECT_EQ(registry->find("small-model")->name, "small");
  EXPECT_FALSE(registry->find("missing"));
}

TEST(BackendRegistry, RoundRobinsWithinTierAndFallsBackWhenTierIsMissing) {
  const BackendRegistry registry({{"a", Tier::Light, "http://a", "m"},
                                  {"b", Tier::Light, "http://b", "m"}});
  EXPECT_NE(registry.pick(Tier::Light).name, registry.pick(Tier::Light).name);
  EXPECT_EQ(registry.pick(Tier::Heavy).name, "a");
}

TEST(BackendRegistry, KeepsAnIndependentRotationPerTier) {
  const BackendRegistry registry({{"l1", Tier::Light, "http://a", "m"},
                                  {"l2", Tier::Light, "http://b", "m"},
                                  {"h1", Tier::Heavy, "http://c", "m"}});
  std::vector<std::string> light;
  for (int i = 0; i < 4; ++i) {
    light.push_back(registry.pick(Tier::Light).name);
    (void)registry.pick(Tier::Heavy);  // interleaved traffic must not skew the light rotation
  }
  EXPECT_EQ(light, (std::vector<std::string>{"l1", "l2", "l1", "l2"}));
}

TEST(BackendRegistry, PinnedModelRotatesAcrossReplicas) {
  const BackendRegistry registry({{"a", Tier::Heavy, "http://a", "qwen"},
                                  {"b", Tier::Heavy, "http://b", "qwen"},
                                  {"c", Tier::Light, "http://c", "tiny"}});
  EXPECT_EQ(registry.pick_pinned("qwen")->name, "a");
  EXPECT_EQ(registry.pick_pinned("qwen")->name, "b");
  EXPECT_EQ(registry.pick_pinned("c")->name, "c");
  EXPECT_FALSE(registry.pick_pinned("missing"));
}

TEST(PolicyChain, PinnedModelWinsOverComplexity) {
  const auto chain = build_policy_chain(RoutingConfig{}, two_tiers());
  const auto request = user_prompt("hi", "big");
  const auto decision = chain->route({request, 0.0, std::nullopt});
  EXPECT_EQ(decision.tier, Tier::Heavy);
  EXPECT_EQ(decision.reason, "pinned");
  EXPECT_EQ(decision.pinned_backend, "big");
}

TEST(PolicyChain, UnknownOrAutoModelIsNotPinned) {
  const auto chain = build_policy_chain(RoutingConfig{}, two_tiers());
  for (const char* model : {"auto", "", "gpt-4o"}) {
    const auto request = user_prompt("hi", model);
    EXPECT_FALSE(chain->route({request, 0.0, std::nullopt}).pinned_backend) << model;
  }
}

TEST(PolicyChain, ComplexityThresholdSplitsTiers) {
  const auto chain = build_policy_chain(RoutingConfig{}, two_tiers());
  const auto request = user_prompt("x");
  EXPECT_EQ(chain->route({request, 0.29, std::nullopt}).tier, Tier::Light);
  EXPECT_EQ(chain->route({request, 0.30, std::nullopt}).tier, Tier::Heavy);
}

TEST(PolicyChain, GpuPressureForcesLightTier) {
  const auto chain = build_policy_chain(RoutingConfig{}, two_tiers());
  const auto request = user_prompt("x");

  const auto hot = chain->route({request, 0.9, gpu(0.5, 90)});
  EXPECT_EQ(hot.tier, Tier::Light);
  EXPECT_EQ(hot.reason.rfind("gpu-pressure", 0), 0U) << hot.reason;

  EXPECT_EQ(chain->route({request, 0.9, gpu(0.95, 60)}).tier, Tier::Light);
  EXPECT_EQ(chain->route({request, 0.9, gpu(0.50, 60)}).tier, Tier::Heavy);
}

TEST(PolicyChain, GpuPressureCanBeDisabled) {
  RoutingConfig config;
  config.gpu_pressure_enabled = false;
  const auto chain = build_policy_chain(config, two_tiers());
  const auto request = user_prompt("x");
  EXPECT_EQ(chain->route({request, 0.9, gpu(0.99, 99)}).tier, Tier::Heavy);
}

TEST(PolicyChain, EvaluatesHandlersInBuildOrderAndStopsAtFirstDecision) {
  int before = 0;
  int after = 0;
  const auto chain = PolicyChainBuilder{}
                         .then(std::make_unique<SpyPolicy>(before))
                         .then(std::make_unique<FallbackPolicy>(Tier::Heavy))
                         .then(std::make_unique<SpyPolicy>(after))
                         .build();
  const auto request = user_prompt("x");
  EXPECT_EQ(chain->route({request, 0.0, std::nullopt}).reason, "fallback");
  EXPECT_EQ(before, 1);
  EXPECT_EQ(after, 0);
}

TEST(PolicyChain, UndecidedChainDefaultsToLight) {
  int calls = 0;
  const auto chain = PolicyChainBuilder{}.then(std::make_unique<SpyPolicy>(calls)).build();
  const auto request = user_prompt("x");
  const auto decision = chain->route({request, 1.0, std::nullopt});
  EXPECT_EQ(decision.tier, Tier::Light);
  EXPECT_EQ(decision.reason, "default");
}

TEST(PolicyChainBuilder, RejectsEmptyChainAndNullHandlers) {
  PolicyChainBuilder builder;
  EXPECT_THROW((void)builder.build(), std::logic_error);
  EXPECT_THROW(builder.then(nullptr), std::invalid_argument);
}

TEST(Router, CombinesEstimatorChainRegistryAndTelemetry) {
  const auto registry = two_tiers();
  const Router router(std::make_shared<LengthEstimator>(10), build_policy_chain({}, registry),
                      registry, std::make_shared<FixedGpu>(std::nullopt));

  const auto light = router.route(user_prompt("hi"));
  EXPECT_EQ(light.backend.name, "small");
  EXPECT_DOUBLE_EQ(light.complexity, 0.2);

  const auto heavy = router.route(user_prompt("a long enough prompt"));
  EXPECT_EQ(heavy.backend.name, "big");
  EXPECT_EQ(heavy.decision.tier, Tier::Heavy);
}

TEST(Router, UsesLatestGpuSample) {
  const auto registry = two_tiers();
  const Router router(std::make_shared<LengthEstimator>(10), build_policy_chain({}, registry),
                      registry, std::make_shared<FixedGpu>(gpu(0.99, 50)));
  EXPECT_EQ(router.route(user_prompt("a long enough prompt")).backend.name, "small");
}

}  // namespace
}  // namespace ir
