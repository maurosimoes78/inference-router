#pragma once

#include <string_view>

namespace ir {

// Observability endpoints served by the router.
inline constexpr std::string_view kApiMetricsPath = "/api/metrics";
inline constexpr std::string_view kApiEventsPath = "/api/events";
inline constexpr std::string_view kApiBackendsPath = "/api/backends";
inline constexpr std::string_view kPrometheusPath = "/metrics";

}  // namespace ir
