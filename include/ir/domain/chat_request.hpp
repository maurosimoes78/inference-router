#pragma once

#include <optional>
#include <string>
#include <vector>

namespace ir {

struct ChatMessage {
  std::string role;
  std::string content;
};

// Provider-neutral view of an OpenAI-style completion request. Only the
// fields that influence routing are modelled; the raw body is forwarded as is.
struct ChatRequest {
  std::string model;
  std::vector<ChatMessage> messages;
  std::optional<int> max_tokens;
  bool stream = false;
};

// Concatenation of every message, used by the complexity estimators.
std::string prompt_text(const ChatRequest& request);

}  // namespace ir
