#include "nba/replay/replay.h"

#include <algorithm>
#include <utility>

namespace nba::replay {

Replay::Replay(std::vector<bus::CanFrame> frames)
    : frames_(std::move(frames)) {
  // Keep timestamps non-decreasing so playback never waits with a negative
  // delay.
  std::stable_sort(frames_.begin(), frames_.end(),
                   [](const bus::CanFrame& left, const bus::CanFrame& right) {
                     return left.timestamp_ns < right.timestamp_ns;
                   });
}

Replay::~Replay() { stop(); }

void Replay::setFrameHandler(FrameHandler handler) {
  std::lock_guard<std::mutex> lock(mutex_);
  handler_ = std::move(handler);
}

void Replay::setFinishedHandler(FinishedHandler handler) {
  std::lock_guard<std::mutex> lock(mutex_);
  finished_ = std::move(handler);
}

void Replay::setSpeed(double speed) {
  speed_.store(speed > 0.0 ? speed : 1.0);
}

std::chrono::nanoseconds Replay::duration() const {
  if (frames_.size() < 2) {
    return std::chrono::nanoseconds(0);
  }
  const std::uint64_t first = frames_.front().timestamp_ns;
  const std::uint64_t last = frames_.back().timestamp_ns;
  return std::chrono::nanoseconds(last > first ? last - first : 0);
}

bool Replay::play() {
  if (frames_.empty()) {
    return false;
  }
  if (playing_.load()) {
    if (paused_.load()) {
      resume();
      return true;
    }
    return false;
  }

  if (thread_.joinable()) {
    thread_.join();
  }

  stop_requested_.store(false);
  step_requested_.store(false);
  skip_requested_.store(false);
  {
    std::lock_guard<std::mutex> lock(mutex_);
    paused_.store(false);
    paused_total_ = std::chrono::nanoseconds(0);
  }
  playing_.store(true);
  thread_ = std::thread(&Replay::run, this);
  return true;
}

void Replay::playBlocking() {
  if (playing_.load() || frames_.empty()) {
    return;
  }
  stop_requested_.store(false);
  step_requested_.store(false);
  skip_requested_.store(false);
  {
    std::lock_guard<std::mutex> lock(mutex_);
    paused_.store(false);
    paused_total_ = std::chrono::nanoseconds(0);
  }
  playing_.store(true);
  run();
}

void Replay::pause() {
  if (!playing_.load()) {
    return;
  }
  {
    std::lock_guard<std::mutex> lock(mutex_);
    if (paused_.load()) {
      return;
    }
    pause_start_ = std::chrono::steady_clock::now();
    paused_.store(true);
  }
  wake_.notify_all();
}

void Replay::resume() {
  if (!playing_.load()) {
    return;
  }
  {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!paused_.load()) {
      return;
    }
    paused_total_ += std::chrono::steady_clock::now() - pause_start_;
    paused_.store(false);
  }
  wake_.notify_all();
}

void Replay::step() {
  if (!playing_.load()) {
    return;
  }
  {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!paused_.load()) {
      pause_start_ = std::chrono::steady_clock::now();
      paused_.store(true);
    }
    step_requested_.store(true);
  }
  wake_.notify_all();
}

void Replay::skip() {
  if (!playing_.load()) {
    return;
  }
  skip_requested_.store(true);
  wake_.notify_all();
}

void Replay::stop() {
  stop_requested_.store(true);
  {
    std::lock_guard<std::mutex> lock(mutex_);
    paused_.store(false);
  }
  wake_.notify_all();
  if (thread_.joinable()) {
    thread_.join();
  }
  playing_.store(false);
  paused_.store(false);
  step_requested_.store(false);
  skip_requested_.store(false);
  std::lock_guard<std::mutex> lock(mutex_);
  paused_total_ = std::chrono::nanoseconds(0);
}

void Replay::run() {
  const std::uint64_t base = frames_.front().timestamp_ns;
  const auto start = std::chrono::steady_clock::now();
  std::size_t index = 0;
  bool stopped = false;

  while (index < frames_.size()) {
    bool skip_this = false;

    // Wait until this frame is due, is stepped, or is skipped.
    for (;;) {
      std::unique_lock<std::mutex> lock(mutex_);
      if (stop_requested_.load()) {
        stopped = true;
        break;
      }
      if (skip_requested_.exchange(false)) {
        skip_this = true;
        break;
      }
      if (paused_.load() && !step_requested_.load()) {
        wake_.wait(lock, [this]() {
          return stop_requested_.load() || skip_requested_.load() ||
                 step_requested_.load() || !paused_.load();
        });
        continue;
      }
      if (paused_.load() && step_requested_.exchange(false)) {
        break;  // deliver exactly one frame, then stay paused
      }

      const std::uint64_t offset_ns =
          frames_[index].timestamp_ns > base
              ? frames_[index].timestamp_ns - base
              : 0;
      const double scaled_ns =
          static_cast<double>(offset_ns) / speed_.load();
      const auto target =
          start + paused_total_ +
          std::chrono::nanoseconds(static_cast<std::int64_t>(scaled_ns));

      if (std::chrono::steady_clock::now() >= target) {
        break;
      }
      wake_.wait_until(lock, target, [this]() {
        return stop_requested_.load() || skip_requested_.load() ||
               paused_.load();
      });
    }

    if (stopped) {
      break;
    }
    if (skip_this) {
      ++index;
      continue;
    }
    if (index >= frames_.size()) {
      break;
    }

    step_requested_.store(false);

    bus::CanFrame frame = frames_[index];
    frame.timestamp_ns = frame.timestamp_ns > base
                             ? frame.timestamp_ns - base
                             : 0;

    FrameHandler handler;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      handler = handler_;
    }
    if (handler) {
      handler(frame);
    }
    ++index;
  }

  FinishedHandler finished;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    finished = finished_;
  }
  playing_.store(false);
  paused_.store(false);
  if (finished) {
    finished();
  }
}

}  // namespace nba::replay
