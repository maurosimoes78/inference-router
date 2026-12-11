#include <gtest/gtest.h>

#include "ir/complexity/estimator_factory.hpp"
#include "ir/complexity/heuristic_estimator.hpp"
#include "ir/complexity/length_estimator.hpp"
#include "ir/config/config.hpp"
#include "test_support.hpp"

namespace ir {
namespace {

using test::user_prompt;

TEST(HeuristicEstimator, ScoresGreetingsLow) {
  const HeuristicEstimator estimator;
  EXPECT_LT(estimator.estimate(user_prompt("Hi there!")), 0.1);
}

TEST(HeuristicEstimator, ScoresReasoningAndCodeHigh) {
  const HeuristicEstimator estimator;
  const auto request = user_prompt(
      "Explain step by step why this algorithm is slow, compare it with a hash map and refactor "
      "it:\n```cpp\nfor (int i = 0; i < n; ++i) { for (int j = 0; j < n; ++j) { f(i, j); } }\n```");
  EXPECT_GT(estimator.estimate(request), 0.5);
}

TEST(HeuristicEstimator, IsMonotonicInRequestedOutput) {
  const HeuristicEstimator estimator;
  auto small = user_prompt("Write a poem");
  auto large = small;
  small.max_tokens = 32;
  large.max_tokens = 2048;
  EXPECT_LT(estimator.estimate(small), estimator.estimate(large));
}

TEST(HeuristicEstimator, AccountsForConversationDepth) {
  const HeuristicEstimator estimator;
  auto shallow = user_prompt("ok");
  auto deep = shallow;
  for (int i = 0; i < 8; ++i) deep.messages.push_back({"user", "ok"});
  EXPECT_LT(estimator.estimate(shallow), estimator.estimate(deep));
}

TEST(HeuristicEstimator, KeywordsAreCaseInsensitiveAndConfigurable) {
  const HeuristicEstimator estimator({0.0, 1.0, 0.0, 0.0, 0.0}, {"Kubernetes"});
  EXPECT_DOUBLE_EQ(estimator.estimate(user_prompt("kubernetes KUBERNETES Kubernetes")), 1.0);
  EXPECT_DOUBLE_EQ(estimator.estimate(user_prompt("explain why")), 0.0);
}

TEST(HeuristicEstimator, StaysWithinUnitInterval) {
  const HeuristicEstimator estimator({1.0, 1.0, 1.0, 1.0, 1.0}, HeuristicEstimator::default_keywords());
  auto request = user_prompt(std::string(10000, 'x') + " explain prove derive ```");
  request.max_tokens = 100000;
  EXPECT_DOUBLE_EQ(estimator.estimate(request), 1.0);
}

TEST(HeuristicEstimator, DefaultThresholdSeparatesTypicalPrompts) {
  const HeuristicEstimator estimator;
  const double threshold = RoutingConfig{}.complexity_threshold;
  for (const char* simple : {"Hi!", "What is the capital of France?",
                             "Translate 'good morning' to Spanish.", "Give me a synonym for happy."}) {
    EXPECT_LT(estimator.estimate(user_prompt(simple)), threshold) << simple;
  }
  for (const char* complex :
       {"Explain step by step why quicksort is fast on average and compare it with mergesort.",
        "Design a rate limiter for an API gateway and explain the failure modes.",
        "Derive the gradient of the softmax cross-entropy loss and prove it equals p - y.",
        "Fix this:\n```cpp\nint f(int* a, int n) { int s = 0; for (int i = 0; i < n; ++i) s += a[i]; return s; }\n```"}) {
    EXPECT_GE(estimator.estimate(user_prompt(complex)), threshold) << complex;
  }
}

TEST(LengthEstimator, SaturatesAtConfiguredLength) {
  const LengthEstimator estimator(100);
  EXPECT_DOUBLE_EQ(estimator.estimate(user_prompt(std::string(50, 'a'))), 0.5);
  EXPECT_DOUBLE_EQ(estimator.estimate(user_prompt(std::string(500, 'a'))), 1.0);
  EXPECT_DOUBLE_EQ(estimator.estimate(ChatRequest{}), 0.0);
}

TEST(EstimatorFactory, BuildsKnownStrategies) {
  EXPECT_EQ(make_estimator("heuristic")->name(), "heuristic");
  EXPECT_EQ(make_estimator("length")->name(), "length");
  EXPECT_THROW(make_estimator("oracle"), std::invalid_argument);
}

}  // namespace
}  // namespace ir
