// Exercise the SocketCAN interface discovery. Does not require an interface
// to be up, so it runs on any Linux machine.

#include <iostream>

#include "nba/bus/can_driver.h"

int main() {
  for (const auto& name : nba::bus::listCanInterfaces()) {
    std::cout << "can interface: " << name << '\n';
  }

  if (nba::bus::isCanInterface("nba-no-such-interface")) {
    std::cerr << "isCanInterface returned true for a missing interface\n";
    return 1;
  }

  return 0;
}
