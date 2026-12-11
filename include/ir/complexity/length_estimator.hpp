#pragma once

#include <cstddef>

#include "ir/complexity/complexity_estimator.hpp"

namespace ir {

// Strategy: complexity grows linearly with prompt length and saturates at
// `saturation_chars`. Cheap and predictable; a good baseline.
class LengthEstimator final : public ComplexityEstimator {
 public:
  explicit LengthEstimator(std::size_t saturation_chars = 4000);

  [[nodiscard]] double estimate(const ChatRequest& request) const override;
  static constexpr std::string_view kName = "length";
  [[nodiscard]] std::string_view name() const noexcept override { return kName; }

 private:
  std::size_t saturation_chars_;
};

}  // namespace ir
