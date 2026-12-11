#pragma once

#include <string>
#include <vector>

#include "ir/complexity/complexity_estimator.hpp"

namespace ir {

// Strategy: weighted sum of cheap lexical features (length, reasoning verbs,
// code, conversation depth and requested output size).
class HeuristicEstimator final : public ComplexityEstimator {
 public:
  struct Weights {
    double length = 0.20;
    double reasoning = 0.35;
    double code = 0.30;
    double depth = 0.075;
    double output = 0.075;
  };

  HeuristicEstimator();
  HeuristicEstimator(Weights weights, std::vector<std::string> reasoning_keywords);

  [[nodiscard]] double estimate(const ChatRequest& request) const override;
  static constexpr std::string_view kName = "heuristic";
  [[nodiscard]] std::string_view name() const noexcept override { return kName; }

  static std::vector<std::string> default_keywords();

 private:
  Weights weights_;
  std::vector<std::string> keywords_;
};

}  // namespace ir
