#include <cstdio>
#include <stdexcept>
#include <string>

#include "ir/routing/policies.hpp"

namespace ir {
namespace {

std::string format_reason(const char* format, double a, double b) {
  char buffer[96];
  std::snprintf(buffer, sizeof buffer, format, a, b);
  return buffer;
}

}  // namespace

RoutingPolicy& RoutingPolicy::set_next(std::unique_ptr<RoutingPolicy> next) {
  next_ = std::move(next);
  return *next_;
}

RouteDecision RoutingPolicy::route(const RoutingContext& context) const {
  if (auto decision = handle(context)) return *decision;
  if (next_) return next_->route(context);
  return RouteDecision{Tier::Light, "default", std::nullopt};
}

PinnedModelPolicy::PinnedModelPolicy(std::shared_ptr<const BackendRegistry> registry)
    : registry_(std::move(registry)) {}

std::optional<RouteDecision> PinnedModelPolicy::handle(const RoutingContext& context) const {
  const auto& model = context.request.model;
  if (model.empty() || model == "auto") return std::nullopt;
  if (auto backend = registry_->find(model)) {
    return RouteDecision{backend->tier, "pinned", backend->name};
  }
  return std::nullopt;
}

GpuPressurePolicy::GpuPressurePolicy(double max_vram_ratio, unsigned max_temperature_c)
    : max_vram_ratio_(max_vram_ratio), max_temperature_c_(max_temperature_c) {}

std::optional<RouteDecision> GpuPressurePolicy::handle(const RoutingContext& context) const {
  if (!context.gpu || context.gpu->devices.empty()) return std::nullopt;
  const double vram = context.gpu->max_vram_ratio();
  const unsigned temperature = context.gpu->max_temperature_c();
  if (vram < max_vram_ratio_ && temperature < max_temperature_c_) return std::nullopt;
  return RouteDecision{Tier::Light,
                       format_reason("gpu-pressure (vram %.0f%%, %.0f C)", vram * 100.0,
                                     static_cast<double>(temperature)),
                       std::nullopt};
}

ComplexityThresholdPolicy::ComplexityThresholdPolicy(double threshold) : threshold_(threshold) {}

std::optional<RouteDecision> ComplexityThresholdPolicy::handle(const RoutingContext& context) const {
  const bool heavy = context.complexity >= threshold_;
  return RouteDecision{heavy ? Tier::Heavy : Tier::Light,
                       format_reason(heavy ? "complexity %.2f >= %.2f" : "complexity %.2f < %.2f",
                                     context.complexity, threshold_),
                       std::nullopt};
}

FallbackPolicy::FallbackPolicy(Tier tier) : tier_(tier) {}

std::optional<RouteDecision> FallbackPolicy::handle(const RoutingContext&) const {
  return RouteDecision{tier_, "fallback", std::nullopt};
}

PolicyChainBuilder& PolicyChainBuilder::then(std::unique_ptr<RoutingPolicy> policy) {
  if (!policy) throw std::invalid_argument("policy must not be null");
  policies_.push_back(std::move(policy));
  return *this;
}

std::unique_ptr<RoutingPolicy> PolicyChainBuilder::build() {
  if (policies_.empty()) throw std::logic_error("policy chain is empty");
  auto head = std::move(policies_.front());
  RoutingPolicy* tail = head.get();
  for (std::size_t i = 1; i < policies_.size(); ++i) tail = &tail->set_next(std::move(policies_[i]));
  policies_.clear();
  return head;
}

}  // namespace ir
