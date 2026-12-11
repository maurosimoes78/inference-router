#pragma once

#include <memory>
#include <string>
#include <string_view>

#include "ir/complexity/complexity_estimator.hpp"

namespace ir {

// Simple Factory: builds an estimator from its configuration name
// ("heuristic" or "length"). Throws std::invalid_argument for unknown names.
std::unique_ptr<ComplexityEstimator> make_estimator(std::string_view name);

[[nodiscard]] bool is_estimator(std::string_view name) noexcept;

}  // namespace ir
