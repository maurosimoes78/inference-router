#include "cli_args.hpp"

#include <stdexcept>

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

int CliArgs::get_int(const std::string& key, int fallback) const {
  return has(key) ? std::stoi(get(key, "")) : fallback;
}

double CliArgs::get_double(const std::string& key, double fallback) const {
  return has(key) ? std::stod(get(key, "")) : fallback;
}
