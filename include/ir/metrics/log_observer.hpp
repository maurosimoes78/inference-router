#pragma once

#include <mutex>
#include <ostream>

#include "ir/metrics/metrics_observer.hpp"

namespace ir {

// Concrete Observer that writes one access-log line per request.
class LogObserver final : public MetricsObserver {
 public:
  explicit LogObserver(std::ostream& out);

  void on_request(const RequestRecord& record) override;

 private:
  std::ostream& out_;
  std::mutex mutex_;
};

}  // namespace ir
