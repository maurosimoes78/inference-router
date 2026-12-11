#pragma once

#include <chrono>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

#include <nlohmann/json_fwd.hpp>

#include "ir/domain/backend.hpp"
#include "ir/routing/policy_chain_factory.hpp"
#include "ir/upstream/upstream_client.hpp"

namespace ir {

class ConfigError : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

struct Config {
  std::string host = "127.0.0.1";
  int port = 8080;
  std::vector<Backend> backends;
  RoutingConfig routing;
  std::string telemetry_mode = "auto";
  std::chrono::milliseconds telemetry_interval{1000};
  std::chrono::milliseconds connect_timeout = UpstreamTimeouts{}.connect;
  std::chrono::milliseconds read_timeout = UpstreamTimeouts{}.read;
  std::string dashboard_dir;
};

// Checks a backend base URL (http://host[:port], no path), drops trailing
// slashes and returns it. Throws ConfigError naming `what`.
std::string normalize_base_url(std::string url, const std::string& what);

// Validates and converts the JSON configuration. Throws ConfigError with the
// offending field on any problem.
Config parse_config(const nlohmann::json& document);
Config load_config(const std::string& path);

// The file as JSON (comments allowed), before validation. Throws ConfigError.
nlohmann::json load_config_document(const std::string& path);

// Sets document[section][key] (or document[key] when `section` is empty)
// before validation, e.g. for command-line overrides. Throws ConfigError when
// the section exists but is not an object.
void override_setting(nlohmann::json& document, const char* section, const char* key,
                      nlohmann::json value);

}  // namespace ir
