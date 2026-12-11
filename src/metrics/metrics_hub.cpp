#include "ir/metrics/metrics_hub.hpp"

#include <stdexcept>

namespace ir {

void MetricsHub::subscribe(std::shared_ptr<MetricsObserver> observer) {
  if (!observer) throw std::invalid_argument("observer must not be null");
  const std::lock_guard lock(mutex_);
  observers_.push_back(std::move(observer));
}

std::vector<std::shared_ptr<MetricsObserver>> MetricsHub::observers() const {
  const std::lock_guard lock(mutex_);
  return observers_;
}

void MetricsHub::publish(const RequestRecord& record) const {
  for (const auto& observer : observers()) observer->on_request(record);
}

void MetricsHub::publish(const GpuSample& sample) const {
  for (const auto& observer : observers()) observer->on_gpu_sample(sample);
}

}  // namespace ir
