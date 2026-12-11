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
  auto& cursor = cursors_[static_cast<std::size_t>(tier)];
  const auto slot = cursor.fetch_add(1, std::memory_order_relaxed) % candidates.size();
  return *candidates[slot];
}

std::optional<Backend> BackendRegistry::pick_pinned(std::string_view name_or_model) const {
  std::vector<const Backend*> replicas;
  for (const auto& backend : backends_) {
    if (backend.name == name_or_model) return backend;
    if (backend.model == name_or_model) replicas.push_back(&backend);
  }
  if (replicas.empty()) return std::nullopt;
  const std::lock_guard lock(model_mutex_);
  auto cursor = model_cursors_.find(name_or_model);
  if (cursor == model_cursors_.end()) {
    cursor = model_cursors_.emplace(std::string(name_or_model), 0).first;
  }
  return *replicas[cursor->second++ % replicas.size()];
}

}  // namespace ir
