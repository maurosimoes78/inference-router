#pragma once

#include <atomic>
#include <memory>
#include <optional>
#include <string_view>
#include <vector>

#include "ir/domain/backend.hpp"

namespace ir {

// Holds the configured upstreams and picks one per tier (round-robin when a
// tier has several replicas, falling back to any backend when it has none).
class BackendRegistry {
 public:
  explicit BackendRegistry(std::vector<Backend> backends);

  [[nodiscard]] const std::vector<Backend>& all() const noexcept { return backends_; }
  [[nodiscard]] std::optional<Backend> find(std::string_view name_or_model) const;
  [[nodiscard]] Backend pick(Tier tier) const;

 private:
  std::vector<Backend> backends_;
  mutable std::atomic<std::size_t> cursor_{0};
};

}  // namespace ir
