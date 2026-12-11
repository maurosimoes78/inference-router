#pragma once

#include <memory>
#include <string_view>

#include "ir/domain/chat_request.hpp"

namespace ir {

// Strategy: scores how demanding a prompt is, in [0, 1]. The router only
// depends on this interface, so new heuristics (or a classifier model) plug in
// without touching the routing policies.
class ComplexityEstimator {
 public:
  virtual ~ComplexityEstimator() = default;

  [[nodiscard]] virtual double estimate(const ChatRequest& request) const = 0;
  [[nodiscard]] virtual std::string_view name() const noexcept = 0;
};

// Simple Factory: builds an estimator from its configuration name
// ("heuristic" or "length"). Throws std::invalid_argument for unknown names.
std::unique_ptr<ComplexityEstimator> make_estimator(std::string_view name);

}  // namespace ir
