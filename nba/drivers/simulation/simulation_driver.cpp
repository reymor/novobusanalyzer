#include "simulation_driver.h"

#include <chrono>
#include <utility>

namespace nba::drivers {

SimulationDriver::~SimulationDriver() { close(); }

bool SimulationDriver::open(const bus::CanChannelConfig& config) {
  close();
  (void)config;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    error_.clear();
    queue_.clear();
  }
  open_ = true;
  running_.store(true);
  start_ns_ = static_cast<std::uint64_t>(
      std::chrono::duration_cast<std::chrono::nanoseconds>(
          std::chrono::steady_clock::now().time_since_epoch())
          .count());
  worker_ = std::thread(&SimulationDriver::workerLoop, this);
  return true;
}

void SimulationDriver::close() {
  running_.store(false);
  {

    std::lock_guard<std::mutex> lock(mutex_);
    condition_.notify_all();
  }
  if (worker_.joinable()) {
    worker_.join();
  }
  open_ = false;
}

bool SimulationDriver::send(const bus::CanFrame& frame) {
  if (!open_) {
    std::lock_guard<std::mutex> lock(mutex_);
    error_ = "channel is not open";
    return false;
  }
  inject(frame);
  return true;
}

void SimulationDriver::inject(const bus::CanFrame& frame) {
  bus::CanFrame copy = frame;
  copy.direction = bus::CanDirection::Rx;
  if (copy.timestamp_ns == 0) {
    const std::uint64_t now = static_cast<std::uint64_t>(
        std::chrono::duration_cast<std::chrono::nanoseconds>(
            std::chrono::steady_clock::now().time_since_epoch())
            .count());
    copy.timestamp_ns = now >= start_ns_ ? now - start_ns_ : 0;
  }

  {
    std::lock_guard<std::mutex> lock(mutex_);
    queue_.push_back(copy);
    condition_.notify_one();
  }
}

void SimulationDriver::setFrameHandler(bus::ICanDriver::FrameHandler handler) {
  std::lock_guard<std::mutex> lock(mutex_);
  handler_ = std::move(handler);
}

std::string SimulationDriver::lastError() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return error_;
}

void SimulationDriver::workerLoop() {
  for (;;) {
    bus::CanFrame frame;
    bus::ICanDriver::FrameHandler handler;
    {
      std::unique_lock<std::mutex> lock(mutex_);
      condition_.wait(lock, [this]() {
        return !running_.load() || !queue_.empty();
      });
      if (!running_.load() && queue_.empty()) {
        break;
      }
      frame = queue_.front();
      queue_.pop_front();
      handler = handler_;
    }
    if (handler) {
      handler(frame);
    }
  }
}

}  // namespace nba::drivers
