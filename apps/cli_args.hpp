#pragma once

#include <map>
#include <string>

// Minimal "--key value" / "--flag" command-line parser shared by the tools.
class CliArgs {
 public:
  CliArgs(int argc, char** argv);

  [[nodiscard]] bool has(const std::string& key) const;
  [[nodiscard]] std::string get(const std::string& key, const std::string& fallback) const;
  [[nodiscard]] int get_int(const std::string& key, int fallback) const;
  [[nodiscard]] double get_double(const std::string& key, double fallback) const;

 private:
  std::map<std::string, std::string> values_;
};
