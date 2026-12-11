#include "cli_args.hpp"

#include <stdexcept>
#include <type_traits>

CliArgs::CliArgs(int argc, char** argv) {
  for (int i = 1; i < argc; ++i) {
    std::string token = argv[i];
    if (token.rfind("--", 0) != 0) throw std::invalid_argument("unexpected argument: " + token);
    token.erase(0, 2);
    const bool has_value = i + 1 < argc && std::string(argv[i + 1]).rfind("--", 0) != 0;
    values_[token] = has_value ? argv[++i] : "";
  }
}

bool CliArgs::has(const std::string& key) const { return values_.count(key) != 0; }

std::string CliArgs::get(const std::string& key, const std::string& fallback) const {
  const auto it = values_.find(key);
  return it == values_.end() ? fallback : it->second;
}

namespace {

// Whole-string conversion: "80abc", "80.5" or "" are errors, not 80.
template <typename T>
T parse_number(const std::string& key, const std::string& text) {
  std::size_t used = 0;
  T value{};
  try {
    if constexpr (std::is_same_v<T, int>) {
      value = std::stoi(text, &used);
    } else {
      value = std::stod(text, &used);
    }
  } catch (const std::exception&) {
    used = 0;
  }
  if (text.empty() || used != text.size()) {
    throw std::invalid_argument("--" + key + " expects a number, got '" + text + "'");
  }
  return value;
}

}  // namespace

int CliArgs::get_int(const std::string& key, int fallback) const {
  return has(key) ? parse_number<int>(key, get(key, "")) : fallback;
}

double CliArgs::get_double(const std::string& key, double fallback) const {
  return has(key) ? parse_number<double>(key, get(key, "")) : fallback;
}
