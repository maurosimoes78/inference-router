#include "ir/upstream/openai_protocol.hpp"

#include <algorithm>
#include <limits>
#include <stdexcept>

#include <nlohmann/json.hpp>

namespace ir {
namespace {

using nlohmann::json;

// Message content is either a string or an array of typed parts.
std::string content_text(const json& content) {
  if (content.is_string()) return content.get<std::string>();
  std::string text;
  if (!content.is_array()) return text;
  for (const auto& part : content) {
    if (part.is_object() && part.contains("type") && part["type"] == "text" && part.contains("text") &&
        part["text"].is_string()) {
      if (!text.empty()) text.push_back('\n');
      text += part["text"].get<std::string>();
    }
  }
  return text;
}

std::optional<int> max_tokens(const json& body) {
  for (const char* key : {"max_tokens", "max_completion_tokens", "n_predict"}) {
    if (!body.contains(key) || !body[key].is_number_integer()) continue;
    if (body[key].is_number_unsigned()) {
      return static_cast<int>(std::min<unsigned long long>(
          body[key].get<unsigned long long>(), std::numeric_limits<int>::max()));
    }
    return static_cast<int>(std::clamp<long long>(body[key].get<long long>(), 0,
                                                  std::numeric_limits<int>::max()));
  }
  return std::nullopt;
}

std::string_view trim_cr(std::string_view line) {
  if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
  return line;
}

// Text produced by one choice, either a full response or a stream delta.
std::string choice_text(const json& choice) {
  if (!choice.is_object()) return {};
  for (const char* container : {"message", "delta"}) {
    if (choice.contains(container) && choice[container].is_object()) {
      const auto& inner = choice[container];
      if (inner.contains("content")) return content_text(inner["content"]);
    }
  }
  if (choice.contains("text") && choice["text"].is_string()) return choice["text"].get<std::string>();
  return {};
}

// A streamed delta produced output when it carries text, reasoning or a tool call.
bool delta_produced_output(const json& choice) {
  if (!choice_text(choice).empty()) return true;
  if (!choice.is_object() || !choice.contains("delta") || !choice["delta"].is_object()) return false;
  const auto& delta = choice["delta"];
  const bool reasoning = delta.contains("reasoning_content") &&
                         delta["reasoning_content"].is_string() &&
                         !delta["reasoning_content"].get<std::string>().empty();
  const bool tool_call = delta.contains("tool_calls") && delta["tool_calls"].is_array() &&
                         !delta["tool_calls"].empty();
  return reasoning || tool_call;
}

std::optional<std::uint64_t> reported_tokens(const json& payload) {
  if (!payload.contains("usage") || !payload["usage"].is_object()) return std::nullopt;
  const auto& usage = payload["usage"];
  if (usage.contains("completion_tokens") && usage["completion_tokens"].is_number_unsigned()) {
    return usage["completion_tokens"].get<std::uint64_t>();
  }
  return std::nullopt;
}

}  // namespace

bool nesting_exceeds(std::string_view text, std::size_t limit) noexcept {
  std::size_t depth = 0;
  bool in_string = false;
  bool escaped = false;
  for (const char c : text) {
    if (in_string) {
      if (escaped) {
        escaped = false;
      } else if (c == '\\') {
        escaped = true;
      } else if (c == '"') {
        in_string = false;
      }
      continue;
    }
    if (c == '"') {
      in_string = true;
    } else if (c == '[' || c == '{') {
      if (++depth > limit) return true;
    } else if ((c == ']' || c == '}') && depth > 0) {
      --depth;
    }
  }
  return false;
}

bool json_flag(const json& object, const char* key) noexcept {
  if (!object.is_object()) return false;
  const auto it = object.find(key);
  return it != object.end() && it->is_boolean() && it->get<bool>();
}

std::string_view upstream_path(ApiKind kind) noexcept {
  return kind == ApiKind::ChatCompletions ? "/v1/chat/completions" : "/v1/completions";
}

namespace {

ChatRequest parse_request_fields(const json& body, ApiKind kind);

}  // namespace

ChatRequest parse_request(const json& body, ApiKind kind) {
  try {
    return parse_request_fields(body, kind);
  } catch (const json::exception& error) {
    throw std::invalid_argument(std::string("malformed request: ") + error.what());
  }
}

namespace {

ChatRequest parse_request_fields(const json& body, ApiKind kind) {
  if (!body.is_object()) throw std::invalid_argument("request body must be a JSON object");

  ChatRequest request;
  request.model = body.contains("model") && body["model"].is_string()
                      ? body["model"].get<std::string>()
                      : std::string{};
  request.max_tokens = max_tokens(body);
  request.stream = json_flag(body, "stream");

  if (kind == ApiKind::ChatCompletions) {
    if (!body.contains("messages") || !body["messages"].is_array() || body["messages"].empty()) {
      throw std::invalid_argument("'messages' must be a non-empty array");
    }
    for (const auto& message : body["messages"]) {
      if (!message.is_object()) throw std::invalid_argument("each message must be an object");
      const auto role = message.find("role");
      request.messages.push_back(
          {role != message.end() && role->is_string() ? role->get<std::string>() : "user",
           message.contains("content") ? content_text(message["content"]) : std::string{}});
    }
    return request;
  }

  if (!body.contains("prompt")) throw std::invalid_argument("'prompt' is required");
  const auto& prompt = body["prompt"];
  if (prompt.is_string()) {
    request.messages.push_back({"user", prompt.get<std::string>()});
  } else if (prompt.is_array()) {
    for (const auto& part : prompt) {
      if (part.is_string()) request.messages.push_back({"user", part.get<std::string>()});
    }
  }
  if (request.messages.empty()) throw std::invalid_argument("'prompt' must be text");
  return request;
}

}  // namespace

std::uint64_t estimate_tokens(std::string_view text) {
  return text.empty() ? 0 : (text.size() + 3) / 4;
}

std::uint64_t completion_tokens(const json& response) {
  if (auto reported = reported_tokens(response)) return *reported;
  std::uint64_t tokens = 0;
  if (response.contains("choices") && response["choices"].is_array()) {
    for (const auto& choice : response["choices"]) tokens += estimate_tokens(choice_text(choice));
  }
  return tokens;
}

void TokenMeter::feed(std::string_view chunk, Clock::time_point now) {
  if (dropping_line_) {  // skip the rest of an oversized line
    const auto end = chunk.find_first_of("\r\n");
    if (end == std::string_view::npos) return;
    chunk.remove_prefix(end);  // the terminator ends the dropped (now empty) line
    dropping_line_ = false;
  }
  // SSE lines end with "\n", "\r\n" or "\r". The buffered tail holds no line
  // end, except a final "\r" kept back in case "\n" opens the next read.
  std::size_t pos = buffer_.size();
  if (pos > 0 && buffer_.back() == '\r') --pos;
  buffer_.append(chunk);
  std::size_t start = 0;
  for (auto end = buffer_.find_first_of("\r\n", pos); end != std::string::npos;
       end = buffer_.find_first_of("\r\n", pos)) {
    std::size_t next = end + 1;
    if (buffer_[end] == '\r') {
      if (next == buffer_.size()) break;  // wait for the next read
      if (buffer_[next] == '\n') ++next;
    }
    consume_line(std::string_view(buffer_).substr(start, end - start), now);
    start = pos = next;
  }
  buffer_.erase(0, start);
  // A trailing CR already ends the line (it is kept so the next read can pair
  // it with an LF), so it does not count towards the line's length.
  const bool line_ended = !buffer_.empty() && buffer_.back() == '\r';
  if (buffer_.size() - (line_ended ? 1 : 0) > kMaxLineBytes) {
    buffer_.assign(line_ended ? "\r" : "");
    dropping_line_ = !line_ended;  // otherwise skip the rest of the line
  }
}

void TokenMeter::consume_line(std::string_view line, Clock::time_point now) {
  constexpr std::string_view prefix = "data:";
  if (line.substr(0, prefix.size()) != prefix) return;
  line.remove_prefix(prefix.size());
  while (!line.empty() && line.front() == ' ') line.remove_prefix(1);

  if (line == kStreamDone) {
    done_ = true;
    return;
  }
  const auto payload = json::parse(line, nullptr, /*allow_exceptions=*/false);
  if (payload.is_discarded() || !payload.is_object()) return;

  if (auto reported = reported_tokens(payload)) reported_ = reported;
  if (!payload.contains("choices") || !payload["choices"].is_array()) return;
  for (const auto& choice : payload["choices"]) {
    if (!delta_produced_output(choice)) continue;
    ++deltas_;
    if (!first_token_at_) first_token_at_ = now;
    last_token_at_ = now;
  }
}

void TokenMeter::finish(Clock::time_point now) {
  if (buffer_.empty()) return;
  consume_line(trim_cr(buffer_), now);
  buffer_.clear();
}

std::uint64_t TokenMeter::tokens() const noexcept { return reported_.value_or(deltas_); }

std::optional<double> TokenMeter::tokens_per_second() const noexcept {
  constexpr auto kMinimumWindow = std::chrono::milliseconds(5);
  if (deltas_ < 2 || !first_token_at_ || !last_token_at_) return std::nullopt;
  const auto window = *last_token_at_ - *first_token_at_;
  if (window < kMinimumWindow) return std::nullopt;
  const double tokens_per_delta = static_cast<double>(tokens()) / static_cast<double>(deltas_);
  return static_cast<double>(deltas_ - 1) * tokens_per_delta /
         std::chrono::duration<double>(window).count();
}

}  // namespace ir
