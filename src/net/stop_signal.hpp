#pragma once

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <memory>
#include <mutex>

namespace ir::net {

// A stop flag that long-running handlers can poll or sleep on; set() wakes
// every sleeper at once. It also counts requests in progress, so the server
// is closed only after they finish. Owned and raised by BackgroundListener.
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

  // RAII: marks one request in progress until the returned handle (and every
  // copy, e.g. one captured by a content provider) is gone.
  [[nodiscard]] std::shared_ptr<void> enter() const {
    {
      const std::lock_guard lock(mutex_);
      ++in_flight_;
    }
    return std::shared_ptr<void>(nullptr, [this](void*) { leave(); });
  }

  // Blocks until no request is in progress.
  void wait_idle() const {
    std::unique_lock lock(mutex_);
    wake_.wait(lock, [this] { return in_flight_ == 0; });
  }

  // Sleeps up to `span`; returns true when stopping (before or during it).
  template <typename Rep, typename Period>
  bool wait_for(std::chrono::duration<Rep, Period> span) const {
    std::unique_lock lock(mutex_);
    return wake_.wait_for(lock, span, [this] { return flag_.load(); });
  }

 private:
  void leave() const {
    {
      const std::lock_guard lock(mutex_);
      --in_flight_;
    }
    wake_.notify_all();
  }

  std::atomic<bool> flag_{false};
  mutable std::size_t in_flight_ = 0;
  mutable std::mutex mutex_;
  mutable std::condition_variable wake_;
};

}  // namespace ir::net
