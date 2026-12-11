#pragma once

#include <string>

#include <nlohmann/json.hpp>

#include "ir/domain/chat_request.hpp"
#include "ir/domain/gpu_sample.hpp"

namespace ir::test {

inline ChatRequest user_prompt(std::string text, std::string model = "auto") {
  ChatRequest request;
  request.model = std::move(model);
  request.messages.push_back({"user", std::move(text)});
  return request;
}

// Body of a single-message chat completion request.
inline nlohmann::json chat_body(const std::string& text, bool stream = false, int max_tokens = 8,
                                const std::string& model = "auto") {
  return {{"model", model},
          {"stream", stream},
          {"max_tokens", max_tokens},
          {"messages", {{{"role", "user"}, {"content", text}}}}};
}

inline GpuSample gpu(double vram_ratio, unsigned temperature_c) {
  GpuDeviceSample device;
  device.name = "test";
  device.memory_total_bytes = 1000;
  device.memory_used_bytes = static_cast<std::uint64_t>(vram_ratio * 1000.0);
  device.temperature_c = temperature_c;
  return GpuSample{std::chrono::system_clock::now(), "test", {device}};
}

}  // namespace ir::test
