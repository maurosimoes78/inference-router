#pragma once

#include <string>

#include "ir/domain/tier.hpp"

namespace ir {

// An upstream OpenAI-compatible server (llama.cpp, vLLM, Ollama, ...).
struct Backend {
  std::string name;
  Tier tier = Tier::Light;
  std::string base_url;  // scheme://host:port
  std::string model;     // model id sent upstream
};

}  // namespace ir
