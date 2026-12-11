#include "ir/metrics/exporters.hpp"

#include <chrono>
#include <cmath>
#include <sstream>

#include <nlohmann/json.hpp>

namespace ir {
namespace {

using nlohmann::json;

std::int64_t epoch_ms(std::chrono::system_clock::time_point at) {
  return std::chrono::duration_cast<std::chrono::milliseconds>(at.time_since_epoch()).count();
}

std::string escape_label(const std::string& value) {
  std::string escaped;
  for (const char c : value) {
    if (c == '\n') {
      escaped += "\\n";
      continue;
    }
    if (c == '\\' || c == '"') escaped.push_back('\\');
    escaped.push_back(c);
  }
  return escaped;
}

std::string format_number(double value) {
  if (std::isinf(value)) return value > 0 ? "+Inf" : "-Inf";
  std::ostringstream out;
  out.precision(10);
  out << value;
  return out.str();
}

std::string label(const char* key, const std::string& value) {
  return std::string(key) + "=\"" + escape_label(value) + '"';
}

// Writes HELP/TYPE once per metric family, then its samples.
class PrometheusWriter {
 public:
  void family(const char* name, const char* type, const char* help) {
    out_ << "# HELP " << name << ' ' << help << '\n' << "# TYPE " << name << ' ' << type << '\n';
  }
  void sample(const std::string& name, const std::string& labels, double value) {
    out_ << name;
    if (!labels.empty()) out_ << '{' << labels << '}';
    out_ << ' ' << format_number(value) << '\n';
  }
  [[nodiscard]] std::string str() const { return out_.str(); }

 private:
  std::ostringstream out_;
};

struct BackendCounter {
  const char* name;
  const char* help;
  double (*value)(const BackendStats&);
};

struct GpuGauge {
  const char* name;
  const char* help;
  double (*value)(const GpuDeviceSample&);
};

}  // namespace

json to_json(const GpuSample& sample) {
  json devices = json::array();
  for (const auto& device : sample.devices) {
    devices.push_back({{"index", device.index},
                       {"name", device.name},
                       {"memory_used_bytes", device.memory_used_bytes},
                       {"memory_total_bytes", device.memory_total_bytes},
                       {"temperature_c", device.temperature_c},
                       {"utilization_pct", device.utilization_pct},
                       {"power_watts", device.power_watts}});
  }
  return {{"timestamp_ms", epoch_ms(sample.at)}, {"source", sample.source}, {"devices", devices}};
}

json to_json(const MetricsSnapshot& snapshot) {
  json backends = json::array();
  for (const auto& backend : snapshot.backends) {
    const double average = backend.requests == 0
                               ? 0.0
                               : backend.latency_ms_sum / static_cast<double>(backend.requests);
    backends.push_back({{"name", backend.name},
                        {"tier", to_string(backend.tier)},
                        {"requests", backend.requests},
                        {"errors", backend.errors},
                        {"completion_tokens", backend.completion_tokens},
                        {"latency_ms_avg", average}});
  }

  json requests = json::array();
  for (const auto& point : snapshot.recent_requests) {
    requests.push_back({{"timestamp_ms", point.timestamp_ms},
                        {"backend", point.backend},
                        {"tier", to_string(point.tier)},
                        {"complexity", point.complexity},
                        {"latency_ms", point.latency_ms},
                        {"ttft_ms", point.time_to_first_token_ms},
                        {"tokens_per_second", point.tokens_per_second},
                        {"completion_tokens", point.completion_tokens},
                        {"streamed", point.streamed},
                        {"ok", point.ok}});
  }

  json gpu_history = json::array();
  for (const auto& sample : snapshot.gpu_history) gpu_history.push_back(to_json(sample));

  return {{"uptime_s", snapshot.uptime_s},
          {"requests_total", snapshot.requests_total},
          {"errors_total", snapshot.errors_total},
          {"completion_tokens_total", snapshot.completion_tokens_total},
          {"latency_p50_ms", snapshot.latency_p50_ms},
          {"latency_p95_ms", snapshot.latency_p95_ms},
          {"ttft_p50_ms", snapshot.time_to_first_token_p50_ms},
          {"tokens_per_second_avg", snapshot.tokens_per_second_avg},
          {"routes_by_tier", snapshot.routes_by_tier},
          {"routes_by_reason", snapshot.routes_by_reason},
          {"backends", backends},
          {"recent_requests", requests},
          {"gpu_history", gpu_history},
          {"gpu_latest", snapshot.gpu_latest ? to_json(*snapshot.gpu_latest) : json(nullptr)}};
}

std::string to_prometheus(const MetricsSnapshot& snapshot) {
  PrometheusWriter writer;

  static constexpr BackendCounter counters[] = {
      {"ir_requests_total", "Proxied requests per backend.",
       [](const BackendStats& b) { return static_cast<double>(b.requests); }},
      {"ir_request_errors_total", "Proxied requests that failed.",
       [](const BackendStats& b) { return static_cast<double>(b.errors); }},
      {"ir_completion_tokens_total", "Completion tokens generated.",
       [](const BackendStats& b) { return static_cast<double>(b.completion_tokens); }},
  };
  for (const auto& counter : counters) {
    writer.family(counter.name, "counter", counter.help);
    for (const auto& backend : snapshot.backends) {
      writer.sample(counter.name,
                    label("backend", backend.name) + ',' +
                        label("tier", std::string(to_string(backend.tier))),
                    counter.value(backend));
    }
  }

  writer.family("ir_routes_total", "counter", "Routing decisions by reason.");
  for (const auto& [reason, count] : snapshot.routes_by_reason) {
    writer.sample("ir_routes_total", label("reason", reason), static_cast<double>(count));
  }

  writer.family("ir_request_latency_ms", "histogram", "End-to-end request latency.");
  const auto& histogram = snapshot.latency;
  for (std::size_t i = 0; i < histogram.upper_bounds_ms.size(); ++i) {
    writer.sample("ir_request_latency_ms_bucket",
                  label("le", format_number(histogram.upper_bounds_ms[i])),
                  static_cast<double>(histogram.cumulative_counts[i]));
  }
  writer.sample("ir_request_latency_ms_bucket", label("le", "+Inf"),
                static_cast<double>(histogram.count));
  writer.sample("ir_request_latency_ms_sum", "", histogram.sum_ms);
  writer.sample("ir_request_latency_ms_count", "", static_cast<double>(histogram.count));

  writer.family("ir_tokens_per_second", "gauge", "Mean generation speed over the recent window.");
  writer.sample("ir_tokens_per_second", "", snapshot.tokens_per_second_avg);
  writer.family("ir_latency_p95_ms", "gauge", "95th percentile latency over the recent window.");
  writer.sample("ir_latency_p95_ms", "", snapshot.latency_p95_ms);

  if (!snapshot.gpu_latest) return writer.str();

  static constexpr GpuGauge gauges[] = {
      {"ir_gpu_memory_used_bytes", "GPU memory in use.",
       [](const GpuDeviceSample& d) { return static_cast<double>(d.memory_used_bytes); }},
      {"ir_gpu_memory_total_bytes", "GPU memory installed.",
       [](const GpuDeviceSample& d) { return static_cast<double>(d.memory_total_bytes); }},
      {"ir_gpu_temperature_celsius", "GPU core temperature.",
       [](const GpuDeviceSample& d) { return static_cast<double>(d.temperature_c); }},
      {"ir_gpu_utilization_percent", "GPU core utilisation.",
       [](const GpuDeviceSample& d) { return static_cast<double>(d.utilization_pct); }},
      {"ir_gpu_power_watts", "GPU board power draw.",
       [](const GpuDeviceSample& d) { return d.power_watts; }},
  };
  const auto& gpu = *snapshot.gpu_latest;
  for (const auto& gauge : gauges) {
    writer.family(gauge.name, "gauge", gauge.help);
    for (const auto& device : gpu.devices) {
      writer.sample(gauge.name,
                    label("gpu", std::to_string(device.index)) + ',' + label("name", device.name) +
                        ',' + label("source", gpu.source),
                    gauge.value(device));
    }
  }
  return writer.str();
}

}  // namespace ir
