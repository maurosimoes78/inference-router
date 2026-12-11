#pragma once

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <mutex>

namespace ir::net {

// A stop flag that long-running handlers can poll or sleep on; set() wakes
// every sleeper at once. Fed by BackgroundListener's stopping hook.
class StopSignal {
 public:
  void set(bool stopping) {
    {
      const std::lock_guard lock(mutex_);
      flag_ = stopping;
    }
    wake_.notify_all();
  }

  [[nodiscard]] bool stopping() const noexcept { return flag_.load(); }

  // Sleeps up to `span`; returns true when stopping (before or during it).
  template <typename Rep, typename Period>
  bool wait_for(std::chrono::duration<Rep, Period> span) const {
    std::unique_lock lock(mutex_);
    return wake_.wait_for(lock, span, [this] { return flag_.load(); });
  }

 private:
  std::atomic<bool> flag_{false};
  mutable std::mutex mutex_;
  mutable std::condition_variable wake_;
};

}  // namespace ir::net
