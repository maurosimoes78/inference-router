#pragma once

#include <memory>
#include <mutex>
#include <vector>

#include "ir/metrics/metrics_observer.hpp"

namespace ir {

// Observer subject: fans events out to the subscribed observers. Thread-safe;
// observers are notified outside the lock so they may take their own locks.
class MetricsHub {
 public:
  void subscribe(std::shared_ptr<MetricsObserver> observer);

  void publish(const RequestRecord& record) const;
  void publish(const GpuSample& sample) const;

 private:
  [[nodiscard]] std::vector<std::shared_ptr<MetricsObserver>> observers() const;

  mutable std::mutex mutex_;
  std::vector<std::shared_ptr<MetricsObserver>> observers_;
};

}  // namespace ir
