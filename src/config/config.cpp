#include "ir/config/config.hpp"

#include <fstream>
#include <string_view>
#include <limits>
#include <regex>
#include <set>

#include <nlohmann/json.hpp>

#include "ir/complexity/estimator_factory.hpp"
#include "ir/telemetry/telemetry_factory.hpp"

namespace ir {
namespace {

using nlohmann::json;

// Keys shared by the parser and the command-line overrides.
constexpr const char* kListen = "listen";
constexpr const char* kHost = "host";
constexpr const char* kPort = "port";
constexpr const char* kTelemetry = "telemetry";
constexpr const char* kMode = "mode";
constexpr const char* kDashboardDir = "dashboard_dir";

// "section.key", or just "key" at the top level.
std::string field(std::string_view where, const char* key) {
  return where.empty() ? std::string(key) : std::string(where) + "." + key;
}

template <typename T>
T read(const json& object, const char* key, T fallback, const std::string& where) {
  if (!object.contains(key)) return fallback;
  try {
    return object.at(key).get<T>();
  } catch (const json::exception&) {
    throw ConfigError(field(where, key) + " has the wrong type");
  }
}

// Integers must be JSON integers within [min, max]; floats and booleans are
// rejected instead of being truncated.
long long read_integer(const json& object, const char* key, long long fallback, long long min,
                       long long max, const std::string& where) {
  if (!object.contains(key)) return fallback;
  const auto& value = object.at(key);
  if (!value.is_number_integer()) throw ConfigError(field(where, key) + " must be an integer");
  if (value.is_number_unsigned() && value.get<unsigned long long>() >
                                        static_cast<unsigned long long>(max)) {
    throw ConfigError(field(where, key) + " is out of range");
  }
  const auto number = value.get<long long>();
  if (number < min || number > max) throw ConfigError(field(where, key) + " is out of range");
  return number;
}

// `where` is a view, not a reference to std::string: binding the result of a
// function that takes a reference to a temporary trips GCC's dangling check.
const json& section(const json& document, const char* key, std::string_view where = {}) {
  static const json empty = json::object();
  if (!document.contains(key)) return empty;
  if (!document[key].is_object()) throw ConfigError(field(where, key) + " must be an object");
  return document[key];
}

Backend parse_backend(const json& entry, std::size_t index) {
  const std::string where = "backends[" + std::to_string(index) + "]";
  if (!entry.is_object()) throw ConfigError(where + " must be an object");

  Backend backend;
  backend.name = read<std::string>(entry, "name", "", where);
  backend.base_url = read<std::string>(entry, "url", "", where);
  backend.model = read<std::string>(entry, "model", backend.name, where);
  const auto tier = tier_from_string(read<std::string>(entry, "tier", "", where));

  if (backend.name.empty()) throw ConfigError(where + ".name is required");
  backend.base_url = normalize_base_url(std::move(backend.base_url), where + ".url");
  if (!tier) throw ConfigError(where + ".tier must be \"light\" or \"heavy\"");
  backend.tier = *tier;
  return backend;
}

std::chrono::milliseconds millis(const json& object, const char* key,
                                 std::chrono::milliseconds fallback, const std::string& where) {
  constexpr long long kOneDayMs = 24LL * 60 * 60 * 1000;
  return std::chrono::milliseconds(read_integer(object, key, fallback.count(), 1, kOneDayMs, where));
}

}  // namespace

// Built without TLS: local inference servers speak plain HTTP. The URL is
// http://host[:port] (the OpenAI paths are appended by the client); a
// trailing "/" is dropped and anything the HTTP client cannot parse is
// rejected here rather than failing on every request.
std::string normalize_base_url(std::string url, const std::string& what) {
  while (url.size() > 1 && url.back() == '/') url.pop_back();
  static const std::regex kUrl(R"(http://([A-Za-z0-9._-]+|\[[0-9A-Fa-f:]+\])(:([0-9]{1,5}))?)");
  std::smatch match;
  if (!std::regex_match(url, match, kUrl)) {
    throw ConfigError(what + " must be http://host[:port] without a path (drop \"/v1\")");
  }
  if (match[3].matched) {
    const int port = std::stoi(match[3].str());
    if (port < 1 || port > 65535) throw ConfigError(what + " has an invalid port");
  }
  return url;
}

Config parse_config(const json& document) {
  if (!document.is_object()) throw ConfigError("configuration must be a JSON object");
  Config config;

  const auto& listen = section(document, kListen);
  config.host = read<std::string>(listen, kHost, config.host, kListen);
  if (config.host.empty()) throw ConfigError("listen.host must not be empty");
  config.port = static_cast<int>(read_integer(listen, kPort, config.port, 0, 65535, kListen));

  if (!document.contains("backends") || !document["backends"].is_array() ||
      document["backends"].empty()) {
    throw ConfigError("backends must be a non-empty array");
  }
  std::set<std::string> names;
  for (std::size_t i = 0; i < document["backends"].size(); ++i) {
    auto backend = parse_backend(document["backends"][i], i);
    if (!names.insert(backend.name).second) {
      throw ConfigError("duplicate backend name: " + backend.name);
    }
    config.backends.push_back(std::move(backend));
  }

  const auto& routing = section(document, "routing");
  auto& r = config.routing;
  r.estimator = read<std::string>(routing, "estimator", r.estimator, "routing");
  r.complexity_threshold =
      read<double>(routing, "complexity_threshold", r.complexity_threshold, "routing");
  if (r.complexity_threshold < 0.0 || r.complexity_threshold > 1.0) {
    throw ConfigError("routing.complexity_threshold must be within [0, 1]");
  }
  if (!is_estimator(r.estimator)) throw ConfigError("routing.estimator: unknown estimator " + r.estimator);
  const auto& pressure = section(routing, "gpu_pressure", "routing");
  r.gpu_pressure_enabled = read<bool>(pressure, "enabled", r.gpu_pressure_enabled, "routing.gpu_pressure");
  r.max_vram_ratio = read<double>(pressure, "max_vram_ratio", r.max_vram_ratio, "routing.gpu_pressure");
  if (r.max_vram_ratio <= 0.0 || r.max_vram_ratio > 1.0) {
    throw ConfigError("routing.gpu_pressure.max_vram_ratio must be within (0, 1]");
  }
  r.max_temperature_c = static_cast<unsigned>(
      read_integer(pressure, "max_temperature_c", r.max_temperature_c, 1, 150, "routing.gpu_pressure"));

  const auto& telemetry = section(document, kTelemetry);
  config.telemetry_mode = read<std::string>(telemetry, kMode, config.telemetry_mode, kTelemetry);
  if (!is_telemetry_mode(config.telemetry_mode)) {
    throw ConfigError("telemetry.mode must be one of: " + telemetry_modes_text(", "));
  }
  config.telemetry_interval =
      millis(telemetry, "interval_ms", config.telemetry_interval, "telemetry");

  const auto& upstream = section(document, "upstream");
  config.connect_timeout = millis(upstream, "connect_timeout_ms", config.connect_timeout, "upstream");
  config.read_timeout = millis(upstream, "read_timeout_ms", config.read_timeout, "upstream");

  config.dashboard_dir = read<std::string>(document, kDashboardDir, "", "");
  return config;
}

json load_config_document(const std::string& path) {
  std::ifstream file(path);
  if (!file) throw ConfigError("cannot open configuration file: " + path);
  auto document = json::parse(file, nullptr, false, /*ignore_comments=*/true);
  if (document.is_discarded()) throw ConfigError("configuration is not valid JSON: " + path);
  return document;
}

Config load_config(const std::string& path) { return parse_config(load_config_document(path)); }

void apply_overrides(json& document, const ConfigOverrides& overrides) {
  if (overrides.host) override_setting(document, kListen, kHost, *overrides.host);
  if (overrides.port) override_setting(document, kListen, kPort, *overrides.port);
  if (overrides.telemetry_mode) override_setting(document, kTelemetry, kMode, *overrides.telemetry_mode);
  if (overrides.dashboard_dir) override_setting(document, "", kDashboardDir, *overrides.dashboard_dir);
}

void override_setting(json& document, const char* section, const char* key, json value) {
  if (!document.is_object()) throw ConfigError("configuration must be a JSON object");
  if (section[0] == '\0') {
    document[key] = std::move(value);
    return;
  }
  auto& target = document[section];
  if (target.is_null()) target = json::object();
  if (!target.is_object()) throw ConfigError(std::string(section) + " must be an object");
  target[key] = std::move(value);
}

}  // namespace ir
