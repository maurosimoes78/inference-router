#pragma once

#include <string>
#include <string_view>

#include <nlohmann/json.hpp>

namespace ir::net {

// One server-sent event frame ("event:" line only when `event` is not empty).
inline std::string sse_frame(std::string_view data, std::string_view event = {}) {
  std::string frame;
  if (!event.empty()) frame.append("event: ").append(event).append("\n");
  frame.append("data: ").append(data).append("\n\n");
  return frame;
}

// OpenAI-style error object.
inline nlohmann::json error_body(const std::string& message, const char* type) {
  return {{"error", {{"message", message}, {"type", type}}}};
}

}  // namespace ir::net
