#ifndef NBA_DRIVERS_SOCKETCAN_SOCKETCAN_DRIVER_H_
#define NBA_DRIVERS_SOCKETCAN_SOCKETCAN_DRIVER_H_

#include <atomic>
#include <mutex>
#include <string>
#include <thread>

#include "nba/bus/can_driver.h"

namespace nba::drivers {

// Linux SocketCAN implementation of the CAN driver interface.
//
// Works with physical interfaces (for example can0 on a PCAN adapter) and
// with the virtual interface vcan0. The interface must already be up; setting
// the bitrate is deliberately left to the operating system (`ip link`), which
// keeps this driver free of root-only netlink calls.
class SocketCanDriver final : public bus::ICanDriver {
 public:
  SocketCanDriver() = default;
  ~SocketCanDriver() override;

  SocketCanDriver(const SocketCanDriver&) = delete;
  SocketCanDriver& operator=(const SocketCanDriver&) = delete;

  std::string name() const override { return "socketcan"; }

  bool open(const bus::CanChannelConfig& config) override;
  void close() override;
  bool isOpen() const override { return socket_ >= 0; }

  bool send(const bus::CanFrame& frame) override;
  void setFrameHandler(bus::ICanDriver::FrameHandler handler) override;
  std::string lastError() const override;

 private:
  void receiveLoop();
  void setError(std::string message);

  int socket_ = -1;
  std::atomic<bool> running_{false};
  std::thread thread_;

  mutable std::mutex mutex_;
  bus::ICanDriver::FrameHandler handler_;
  std::string error_;
};

}  // namespace nba::drivers

#endif  // NBA_DRIVERS_SOCKETCAN_SOCKETCAN_DRIVER_H_
