// Verify that the simulation driver delivers sent frames to the handler.

#include <chrono>
#include <condition_variable>
#include <mutex>

#include "nba/bus/can_driver.h"
#include "simulation_driver.h"

int main() {
  nba::drivers::SimulationDriver driver;

  std::mutex mutex;
  std::condition_variable condition;
  bool received = false;
  nba::bus::CanFrame got;

  driver.setFrameHandler([&](const nba::bus::CanFrame& frame) {
    std::lock_guard<std::mutex> lock(mutex);
    got = frame;
    received = true;
    condition.notify_one();
  });

  nba::bus::CanChannelConfig config;
  config.interface_name = "sim";
  if (!driver.open(config)) {
    return 1;
  }

  nba::bus::IFrameSource* source = &driver;
  if (!source->isRunning() || source->name() != "simulation") {
    return 2;
  }

  nba::bus::CanFrame frame;
  frame.id = 0x123;
  frame.dlc = 3;
  frame.data[0] = 0x11;
  frame.data[1] = 0x22;
  frame.data[2] = 0x33;
  if (!driver.send(frame)) {
    return 2;
  }

  {
    std::unique_lock<std::mutex> lock(mutex);
    if (!condition.wait_for(lock, std::chrono::seconds(2),
                            [&]() { return received; })) {
      return 3;
    }
  }

  if (got.id != 0x123 || got.dlc != 3 || got.data[0] != 0x11 ||
      got.data[1] != 0x22 || got.data[2] != 0x33) {
    return 4;
  }

  // CAN FD payload.
  {
    std::lock_guard<std::mutex> lock(mutex);
    received = false;
  }
  nba::bus::CanFrame fd;
  fd.id = 0x456;
  fd.fd = true;
  fd.dlc = 16;
  for (std::uint8_t i = 0; i < fd.dlc; ++i) {
    fd.data[i] = i;
  }
  if (!driver.send(fd)) {
    return 7;
  }
  {
    std::unique_lock<std::mutex> lock(mutex);
    if (!condition.wait_for(lock, std::chrono::seconds(2),
                            [&]() { return received; })) {
      return 8;
    }
  }
  if (!got.fd || got.dlc != 16 || got.data[15] != 15) {
    return 9;
  }

  source->stop();
  return 0;
}
