#ifndef NBA_DRIVERS_SIMULATION_SIMULATION_DRIVER_H_
#define NBA_DRIVERS_SIMULATION_SIMULATION_DRIVER_H_

#include <atomic>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <string>
#include <thread>

#include "nba/bus/can_driver.h"

namespace nba::drivers {

// In-process CAN bus used for tests and for UI development without hardware.
//
// Frames passed to send() are echoed back through the frame handler as
// received frames. inject() adds a frame without a prior send(), which is
// useful for replay and for scripted test traffic.
class SimulationDriver final : public bus::ICanDriver {
 public:
  SimulationDriver() = default;
  ~SimulationDriver() override;

  SimulationDriver(const SimulationDriver&) = delete;
  SimulationDriver& operator=(const SimulationDriver&) = delete;

  std::string name() const override { return "simulation"; }

  bool open(const bus::CanChannelConfig& config) override;
  void close() override;
  bool isOpen() const override { return open_; }

  bool send(const bus::CanFrame& frame) override;

  void setFrameHandler(bus::ICanDriver::FrameHandler handler) override;
  std::string lastError() const override;

  // Deliver a frame to the handler without going through send().
  void inject(const bus::CanFrame& frame);

 private:
  void workerLoop();

  bool open_ = false;
  std::atomic<bool> running_{false};
  std::thread worker_;
  std::uint64_t start_ns_ = 0;

  mutable std::mutex mutex_;
  std::condition_variable condition_;
  std::deque<bus::CanFrame> queue_;
  bus::ICanDriver::FrameHandler handler_;
  std::string error_;
};

}  // namespace nba::drivers

#endif  // NBA_DRIVERS_SIMULATION_SIMULATION_DRIVER_H_
