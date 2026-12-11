#pragma once

#include <chrono>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

#include <nlohmann/json_fwd.hpp>

#include "ir/domain/backend.hpp"
#include "ir/routing/routing_config.hpp"
#include "ir/server/server_defaults.hpp"
#include "ir/telemetry/telemetry_factory.hpp"
#include "ir/upstream/upstream_client.hpp"

namespace ir {

class ConfigError : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

struct Config {
  std::string host = std::string(kDefaultListenHost);
  int port = kDefaultListenPort;
  std::vector<Backend> backends;
  RoutingConfig routing;
  std::string telemetry_mode = std::string(kDefaultTelemetryMode);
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

// Values given on the command line; each set one replaces the file's.
struct ConfigOverrides {
  std::optional<std::string> host;
  std::optional<int> port;
  std::optional<std::string> telemetry_mode;
  std::optional<std::string> dashboard_dir;
};

// Writes the overrides into the document (so they go through the same
// validation as the file). Throws ConfigError for a malformed section.
void apply_overrides(nlohmann::json& document, const ConfigOverrides& overrides);

// Sets document[section][key] (or document[key] when `section` is empty)
// before validation, e.g. for command-line overrides. Throws ConfigError when
// the section exists but is not an object.
void override_setting(nlohmann::json& document, const char* section, const char* key,
                      nlohmann::json value);

}  // namespace ir
