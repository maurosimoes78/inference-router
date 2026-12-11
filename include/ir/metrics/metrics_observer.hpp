#pragma once

#include "ir/domain/gpu_sample.hpp"
#include "ir/domain/request_record.hpp"

namespace ir {

// Observer: receives every completed request and every GPU sample. Both hooks
// default to no-ops so an observer only overrides what it cares about.
class MetricsObserver {
 public:
  virtual ~MetricsObserver() = default;

  virtual void on_request(const RequestRecord& /*record*/) {}
  virtual void on_gpu_sample(const GpuSample& /*sample*/) {}
};

}  // namespace ir
