#include "ir/routing/backend_registry.hpp"

#include <stdexcept>

namespace ir {

BackendRegistry::BackendRegistry(std::vector<Backend> backends) : backends_(std::move(backends)) {
  if (backends_.empty()) throw std::invalid_argument("at least one backend is required");
}

std::optional<Backend> BackendRegistry::find(std::string_view name_or_model) const {
  for (const auto& backend : backends_) {
    if (backend.name == name_or_model || backend.model == name_or_model) return backend;
  }
  return std::nullopt;
}

Backend BackendRegistry::pick(Tier tier) const {
  std::vector<const Backend*> candidates;
  for (const auto& backend : backends_) {
    if (backend.tier == tier) candidates.push_back(&backend);
  }
  if (candidates.empty()) return backends_.front();
  const auto slot = cursor_.fetch_add(1, std::memory_order_relaxed) % candidates.size();
  return *candidates[slot];
}

}  // namespace ir
