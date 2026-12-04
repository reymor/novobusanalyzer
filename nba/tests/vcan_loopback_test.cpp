// End-to-end SocketCAN loopback test on vcan0.
//
// Returns 77 (CTest SKIP_RETURN_CODE) when vcan0 is not available, so the
// test is harmless on machines without the virtual bus.

#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <mutex>

#include "nba/bus/can_driver.h"
#include "socketcan_driver.h"

int main() {
  if (!nba::bus::isCanInterface("vcan0")) {
    std::cout << "vcan0 not present, skipping\n";
    return 77;
  }

  nba::drivers::SocketCanDriver driver;
  std::mutex mutex;
  std::condition_variable condition;
  bool received = false;
  nba::bus::CanFrame got;

  driver.setFrameHandler([&](const nba::bus::CanFrame& frame) {
    if (frame.id != 0x321) {
      return;
    }
    std::lock_guard<std::mutex> lock(mutex);
    got = frame;
    received = true;
    condition.notify_one();
  });

  nba::bus::CanChannelConfig config;
  config.interface_name = "vcan0";
  config.loopback = true;
  config.receive_own_messages = true;
  if (!driver.open(config)) {
    std::cerr << "open failed: " << driver.lastError() << '\n';
    return 1;
  }

  nba::bus::CanFrame frame;
  frame.id = 0x321;
  frame.dlc = 8;
  for (std::uint8_t i = 0; i < frame.dlc; ++i) {
    frame.data[i] = static_cast<std::uint8_t>(0xA0 + i);
  }
  if (!driver.send(frame)) {
    std::cerr << "send failed: " << driver.lastError() << '\n';
    driver.close();
    return 2;
  }

  {
    std::unique_lock<std::mutex> lock(mutex);
    if (!condition.wait_for(lock, std::chrono::seconds(2),
                            [&]() { return received; })) {
      std::cerr << "loopback frame was not received\n";
      driver.close();
      return 3;
    }
  }
  driver.close();

  if (got.id != 0x321 || got.dlc != 8 || got.data[0] != 0xA0 ||
      got.data[7] != 0xA7) {
    std::cerr << "unexpected loopback payload\n";
    return 4;
  }
  return 0;
}
