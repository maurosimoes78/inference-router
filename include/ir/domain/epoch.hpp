#pragma once

#include <chrono>
#include <cstdint>

namespace ir {

// Milliseconds since the Unix epoch, the timestamp unit of every exporter.
inline std::int64_t to_epoch_ms(std::chrono::system_clock::time_point at) noexcept {
  return std::chrono::duration_cast<std::chrono::milliseconds>(at.time_since_epoch()).count();
}

}  // namespace ir
