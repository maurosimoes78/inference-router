#pragma once

// Wire formats shared by the outgoing HTTP client and the servers: content
// types, OpenAI error objects and server-sent event frames. A leaf: it
// depends on nothing in the project.

#include <algorithm>
#include <cstddef>
#include <string>
#include <string_view>

#include <nlohmann/json.hpp>

namespace ir::wire {

inline constexpr const char* kJsonType = "application/json";
inline constexpr const char* kEventStreamType = "text/event-stream";
inline constexpr const char* kTextType = "text/plain";
inline constexpr const char* kContentTypeHeader = "Content-Type";
inline constexpr const char* kHealthPath = "/healthz";

// OpenAI error types.
inline constexpr const char* kInvalidRequestError = "invalid_request_error";
inline constexpr const char* kUpstreamError = "upstream_error";
inline constexpr const char* kServerError = "server_error";

// Serialises without throwing: invalid UTF-8 (e.g. a Latin-1 upstream error
// page) is replaced instead of raising json::type_error.
inline std::string to_text(const nlohmann::json& value) {
  return value.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
}

// Length of the prefix of `stream` made of complete server-sent events, i.e.
// up to and including the last blank line. The SSE spec allows "\n", "\r\n"
// and "\r" line endings, so a blank line is any of "\n\n", "\r\n\r\n", "\r\r".
inline std::size_t complete_events_length(std::string_view stream) {
  std::size_t end = 0;
  for (const std::string_view separator : {std::string_view("\n\n"), std::string_view("\r\n\r\n"),
                                           std::string_view("\r\r")}) {
    const auto at = stream.rfind(separator);
    if (at != std::string_view::npos) end = std::max(end, at + separator.size());
  }
  return end;
}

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

}  // namespace ir::wire
