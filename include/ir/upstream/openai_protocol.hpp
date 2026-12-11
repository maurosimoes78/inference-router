#pragma once

#include <chrono>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include <nlohmann/json_fwd.hpp>

#include "ir/domain/chat_request.hpp"

namespace ir {

enum class ApiKind { ChatCompletions, Completions };

std::string_view upstream_path(ApiKind kind) noexcept;

// Extracts the routing-relevant view of a request body. Throws
// std::invalid_argument when the body is not a valid request of that kind.
ChatRequest parse_request(const nlohmann::json& body, ApiKind kind);

// Completion tokens of a non-streamed response: `usage.completion_tokens`
// when the server reports it, otherwise an estimate from the generated text.
std::uint64_t completion_tokens(const nlohmann::json& response);

// Rough token estimate (about four characters per token) for servers that do
// not report usage.
std::uint64_t estimate_tokens(std::string_view text);

// Incremental parser for an OpenAI server-sent-event stream. Counts content
// deltas as they arrive and records when the first one was seen. Feed it raw
// network chunks in any split.
class TokenMeter {
 public:
  using Clock = std::chrono::steady_clock;

  void feed(std::string_view chunk, Clock::time_point now = Clock::now());

  // Reported usage wins over the delta count when the stream included it.
  [[nodiscard]] std::uint64_t tokens() const noexcept;
  [[nodiscard]] std::optional<Clock::time_point> first_token_at() const noexcept {
    return first_token_at_;
  }
  [[nodiscard]] bool done() const noexcept { return done_; }

 private:
  void consume_line(std::string_view line, Clock::time_point now);

  std::string buffer_;
  std::uint64_t deltas_ = 0;
  std::optional<std::uint64_t> reported_;
  std::optional<Clock::time_point> first_token_at_;
  bool done_ = false;
};

}  // namespace ir
