#include "ir/metrics/log_observer.hpp"

#include <cstdio>

namespace ir {

LogObserver::LogObserver(std::ostream& out) : out_(out) {}

void LogObserver::on_request(const RequestRecord& record) {
  char line[256];
  std::snprintf(line, sizeof line, "%d %-6s %-12s %8.1f ms %6.1f tok/s c=%.2f %s", record.status,
                std::string(to_string(record.tier)).c_str(), record.backend.c_str(),
                record.latency_ms, record.tokens_per_second, record.complexity,
                record.reason.c_str());
  const std::lock_guard lock(mutex_);
  out_ << line << '\n' << std::flush;
}

}  // namespace ir
