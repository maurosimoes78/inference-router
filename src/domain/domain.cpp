#include <algorithm>

#include "ir/domain/chat_request.hpp"
#include "ir/domain/gpu_sample.hpp"
#include "ir/domain/tier.hpp"

namespace ir {

std::string prompt_text(const ChatRequest& request) {
  std::string text;
  for (const auto& message : request.messages) {
    if (!text.empty()) text.push_back('\n');
    text += message.content;
  }
  return text;
}

std::string_view to_string(Tier tier) noexcept {
  return tier == Tier::Heavy ? "heavy" : "light";
}

std::optional<Tier> tier_from_string(std::string_view text) noexcept {
  if (text == "light") return Tier::Light;
  if (text == "heavy") return Tier::Heavy;
  return std::nullopt;
}

double GpuSample::max_vram_ratio() const noexcept {
  double ratio = 0.0;
  for (const auto& device : devices) {
    if (device.memory_total_bytes == 0) continue;
    ratio = std::max(ratio, static_cast<double>(device.memory_used_bytes) /
                                static_cast<double>(device.memory_total_bytes));
  }
  return ratio;
}

unsigned GpuSample::max_temperature_c() const noexcept {
  unsigned temperature = 0;
  for (const auto& device : devices) temperature = std::max(temperature, device.temperature_c);
  return temperature;
}

}  // namespace ir
