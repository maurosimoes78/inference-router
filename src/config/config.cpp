#include "ir/config/config.hpp"

#include <fstream>
#include <set>

#include <nlohmann/json.hpp>

#include "ir/complexity/complexity_estimator.hpp"
#include "ir/routing/policies.hpp"
#include "ir/telemetry/telemetry_factory.hpp"

namespace ir {
namespace {

using nlohmann::json;

template <typename T>
T read(const json& object, const char* key, T fallback, const std::string& where) {
  if (!object.contains(key)) return fallback;
  try {
    return object.at(key).get<T>();
  } catch (const json::exception&) {
    throw ConfigError(where + "." + key + " has the wrong type");
  }
}

const json& section(const json& document, const char* key) {
  static const json empty = json::object();
  if (!document.contains(key)) return empty;
  if (!document[key].is_object()) throw ConfigError(std::string(key) + " must be an object");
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
  // Built without TLS: local inference servers speak plain HTTP. The URL is
  // scheme://host[:port]; the OpenAI paths are appended by the client, so a
  // trailing "/" is dropped and any other path is rejected.
  constexpr std::string_view scheme = "http://";
  if (backend.base_url.rfind(scheme, 0) != 0) {
    throw ConfigError(where + ".url must start with http://");
  }
  while (backend.base_url.size() > scheme.size() && backend.base_url.back() == '/') {
    backend.base_url.pop_back();
  }
  const auto authority = std::string_view(backend.base_url).substr(scheme.size());
  if (authority.empty() || authority.find('/') != std::string_view::npos) {
    throw ConfigError(where + ".url must be http://host[:port] without a path (drop \"/v1\")");
  }
  if (!tier) throw ConfigError(where + ".tier must be \"light\" or \"heavy\"");
  backend.tier = *tier;
  return backend;
}

std::chrono::milliseconds millis(const json& object, const char* key,
                                 std::chrono::milliseconds fallback, const std::string& where) {
  const auto value = read<long long>(object, key, fallback.count(), where);
  if (value <= 0) throw ConfigError(where + "." + key + " must be positive");
  return std::chrono::milliseconds(value);
}

}  // namespace

Config parse_config(const json& document) {
  if (!document.is_object()) throw ConfigError("configuration must be a JSON object");
  Config config;

  const auto& listen = section(document, "listen");
  config.host = read<std::string>(listen, "host", config.host, "listen");
  config.port = read<int>(listen, "port", config.port, "listen");
  if (config.port < 0 || config.port > 65535) throw ConfigError("listen.port is out of range");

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
  try {
    (void)make_estimator(r.estimator);
  } catch (const std::invalid_argument& error) {
    throw ConfigError(std::string("routing.estimator: ") + error.what());
  }
  const auto& pressure = section(routing, "gpu_pressure");
  r.gpu_pressure_enabled = read<bool>(pressure, "enabled", r.gpu_pressure_enabled, "gpu_pressure");
  r.max_vram_ratio = read<double>(pressure, "max_vram_ratio", r.max_vram_ratio, "gpu_pressure");
  if (r.max_vram_ratio <= 0.0 || r.max_vram_ratio > 1.0) {
    throw ConfigError("gpu_pressure.max_vram_ratio must be within (0, 1]");
  }
  const int temperature = read<int>(pressure, "max_temperature_c",
                                    static_cast<int>(r.max_temperature_c), "gpu_pressure");
  if (temperature <= 0 || temperature > 150) {
    throw ConfigError("gpu_pressure.max_temperature_c must be within (0, 150]");
  }
  r.max_temperature_c = static_cast<unsigned>(temperature);

  const auto& telemetry = section(document, "telemetry");
  config.telemetry_mode = read<std::string>(telemetry, "mode", config.telemetry_mode, "telemetry");
  if (!is_telemetry_mode(config.telemetry_mode)) {
    throw ConfigError("telemetry.mode must be one of: " + telemetry_modes_text(", "));
  }
  config.telemetry_interval =
      millis(telemetry, "interval_ms", config.telemetry_interval, "telemetry");

  const auto& upstream = section(document, "upstream");
  config.connect_timeout = millis(upstream, "connect_timeout_ms", config.connect_timeout, "upstream");
  config.read_timeout = millis(upstream, "read_timeout_ms", config.read_timeout, "upstream");

  config.dashboard_dir = read<std::string>(document, "dashboard_dir", "", "config");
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

std::unique_ptr<RoutingPolicy> build_policy_chain(const RoutingConfig& routing,
                                                  std::shared_ptr<const BackendRegistry> registry) {
  PolicyChainBuilder builder;
  builder.then(std::make_unique<PinnedModelPolicy>(std::move(registry)));
  if (routing.gpu_pressure_enabled) {
    builder.then(
        std::make_unique<GpuPressurePolicy>(routing.max_vram_ratio, routing.max_temperature_c));
  }
  builder.then(std::make_unique<ComplexityThresholdPolicy>(routing.complexity_threshold));
  builder.then(std::make_unique<FallbackPolicy>(Tier::Light));
  return builder.build();
}

}  // namespace ir
