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

void Replay::setSpeed(double speed) { speed_ = speed > 0.0 ? speed : 1.0; }

std::chrono::nanoseconds Replay::duration() const {
  if (frames_.size() < 2) {
    return std::chrono::nanoseconds(0);
  }
  const std::uint64_t first = frames_.front().timestamp_ns;
  const std::uint64_t last = frames_.back().timestamp_ns;
  return std::chrono::nanoseconds(last > first ? last - first : 0);
}

bool Replay::play() {
  if (playing_.load() || frames_.empty()) {
    return false;
  }

  stop_requested_.store(false);
  playing_.store(true);
  thread_ = std::thread(&Replay::run, this);
  return true;
}

void Replay::playBlocking() {
  if (playing_.load() || frames_.empty()) {
    return;
  }
  stop_requested_.store(false);
  playing_.store(true);
  run();
}

void Replay::stop() {
  stop_requested_.store(true);
  {
    std::lock_guard<std::mutex> lock(mutex_);
    wake_.notify_all();
  }
  if (thread_.joinable()) {
    thread_.join();
  }
}

void Replay::run() {
  const std::uint64_t base = frames_.front().timestamp_ns;
  const auto start = std::chrono::steady_clock::now();

  for (const auto& source : frames_) {
    if (stop_requested_.load()) {
      break;
    }

    const std::uint64_t offset_ns =
        source.timestamp_ns > base ? source.timestamp_ns - base : 0;
    const double scaled_ns = static_cast<double>(offset_ns) / speed_;
    const auto target =
        start + std::chrono::nanoseconds(static_cast<std::int64_t>(scaled_ns));

    {
      std::unique_lock<std::mutex> lock(mutex_);
      wake_.wait_until(lock, target, [this]() {
        return stop_requested_.load();
      });
    }
    if (stop_requested_.load()) {
      break;
    }

    bus::CanFrame frame = source;
    frame.timestamp_ns = offset_ns;

    FrameHandler handler;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      handler = handler_;
    }
    if (handler) {
      handler(frame);
    }
  }

  FinishedHandler finished;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    finished = finished_;
  }
  playing_.store(false);
  if (finished) {
    finished();
  }
}

}  // namespace nba::replay
