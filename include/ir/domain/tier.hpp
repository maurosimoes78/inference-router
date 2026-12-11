#pragma once

#include <optional>
#include <string_view>

namespace ir {

// Capacity class of a backend: a small fast model or a large capable one.
enum class Tier { Light, Heavy };

std::string_view to_string(Tier tier) noexcept;
std::optional<Tier> tier_from_string(std::string_view text) noexcept;

}  // namespace ir
