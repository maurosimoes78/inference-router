#pragma once

#include <memory>
#include <optional>
#include <string>
#include <string_view>

#include "ir/domain/chat_request.hpp"
#include "ir/domain/gpu_sample.hpp"
#include "ir/domain/tier.hpp"

namespace ir {

// Model id a client sends to let the router choose.
inline constexpr std::string_view kAutoModel = "auto";

struct RoutingContext {
  const ChatRequest& request;
  double complexity = 0.0;
  std::optional<GpuSample> gpu;
};

struct RouteDecision {
  Tier tier = Tier::Light;
  std::string reason;
  std::optional<std::string> pinned_backend;  // backend name or upstream model id
};

// Chain of Responsibility: each policy either decides or hands the request to
// the next one. route() is a Template Method around the handle() hook.
class RoutingPolicy {
 public:
  virtual ~RoutingPolicy() = default;

  // Appends `next` after this handler and returns it, so chains read in order.
  RoutingPolicy& set_next(std::unique_ptr<RoutingPolicy> next);

  [[nodiscard]] RouteDecision route(const RoutingContext& context) const;

 protected:
  [[nodiscard]] virtual std::optional<RouteDecision> handle(const RoutingContext& context) const = 0;

 private:
  std::unique_ptr<RoutingPolicy> next_;
};

}  // namespace ir
