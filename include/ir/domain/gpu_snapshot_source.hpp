#pragma once

#include <optional>

#include "ir/domain/gpu_sample.hpp"

namespace ir {

// Read side of the GPU telemetry: the latest sample, if any. Lives in the
// domain so routing and telemetry depend on it, not on each other.
class GpuSnapshotSource {
 public:
  virtual ~GpuSnapshotSource() = default;
  [[nodiscard]] virtual std::optional<GpuSample> latest() const = 0;
};

}  // namespace ir
