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

inline constexpr std::string_view kModelsPath = "/v1/models";

// Payload of the last event of an OpenAI stream ("data: [DONE]").
inline constexpr std::string_view kStreamDone = "[DONE]";

// object[key] when it is a boolean; absent, null or any other type is false
// (OpenAI clients send null for "not set").
[[nodiscard]] bool json_flag(const nlohmann::json& object, const char* key) noexcept;

// Copying or serialising JSON recurses once per nesting level, so a request
// nested deeper than this is refused before it is parsed.
inline constexpr std::size_t kMaxJsonDepth = 64;

// True when `text` nests arrays/objects deeper than `limit` (strings are
// skipped, so brackets inside them do not count).
[[nodiscard]] bool nesting_exceeds(std::string_view text, std::size_t limit) noexcept;

// Extracts the routing-relevant view of a request body. Throws
// std::invalid_argument when the body is not a valid request of that kind.
ChatRequest parse_request(const nlohmann::json& body, ApiKind kind);

// Completion tokens of a non-streamed response: `usage.completion_tokens`
// when the server reports it, otherwise an estimate from the generated text.
std::uint64_t completion_tokens(const nlohmann::json& response);

// Rough token estimate (about four characters per token) for servers that do
// not report usage.
std::uint64_t estimate_tokens(std::string_view text);

// Incremental parser for an OpenAI server-sent-event stream. Counts generated
// deltas (content, reasoning or tool calls) and records when the first and the
// last one arrived. Feed it raw network chunks in any split.
class TokenMeter {
 public:
  using Clock = std::chrono::steady_clock;

  void feed(std::string_view chunk, Clock::time_point now = Clock::now());

  // Parses a trailing line that was not terminated by a newline.
  void finish(Clock::time_point now = Clock::now());

  // Reported usage wins over the delta count when the stream included it.
  [[nodiscard]] std::uint64_t tokens() const noexcept;
  [[nodiscard]] std::optional<Clock::time_point> first_token_at() const noexcept {
    return first_token_at_;
  }
  [[nodiscard]] bool done() const noexcept { return done_; }
  [[nodiscard]] std::uint64_t deltas() const noexcept { return deltas_; }

  // Decode speed between the first and the last delta, scaled to tokens when
  // the server reported usage. Empty when fewer than two deltas were seen or
  // they arrived too close together to measure (e.g. in one network read).
  [[nodiscard]] std::optional<double> tokens_per_second() const noexcept;

 private:
  void consume_line(std::string_view line, Clock::time_point now);

  // Longest SSE line kept; a longer one is dropped instead of growing forever.
  static constexpr std::size_t kMaxLineBytes = 1u << 20;

  std::string buffer_;
  bool dropping_line_ = false;
  std::uint64_t deltas_ = 0;
  std::optional<std::uint64_t> reported_;
  std::optional<Clock::time_point> first_token_at_;
  std::optional<Clock::time_point> last_token_at_;
  bool done_ = false;
};

}  // namespace ir
