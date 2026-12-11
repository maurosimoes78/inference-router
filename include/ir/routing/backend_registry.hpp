#pragma once

#include <array>
#include <atomic>
#include <map>
#include <memory>
#include <mutex>
#include <string>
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

  // A backend by name, or round-robin across the backends serving that
  // upstream model id. Empty when nothing matches.
  [[nodiscard]] std::optional<Backend> pick_pinned(std::string_view name_or_model) const;

 private:
  std::vector<Backend> backends_;
  mutable std::array<std::atomic<std::size_t>, 2> cursors_{};  // one per Tier
  mutable std::mutex model_mutex_;
  mutable std::map<std::string, std::size_t, std::less<>> model_cursors_;
};

}  // namespace ir
