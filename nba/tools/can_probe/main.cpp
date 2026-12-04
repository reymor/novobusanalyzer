#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include "nba/bus/can_driver.h"
#include "socketcan_driver.h"

namespace {

void printUsage() {
  std::cout
      << "usage:\n"
      << "  can_probe list\n"
      << "  can_probe recv <interface> [seconds]\n"
      << "  can_probe send <interface> <id-hex> [data-hex] [--fd] [--brs]\n"
      << "\nexamples:\n"
      << "  can_probe list\n"
      << "  can_probe recv vcan0 5\n"
      << "  can_probe send vcan0 123 1122334455667788\n";
}

std::vector<std::uint8_t> parseHexBytes(const std::string& text) {
  std::vector<std::uint8_t> bytes;
  if (text.size() % 2 != 0) {
    return bytes;
  }
  for (std::size_t i = 0; i < text.size(); i += 2) {
    const std::string pair = text.substr(i, 2);
    char* end = nullptr;
    const long value = std::strtol(pair.c_str(), &end, 16);
    if (end == nullptr || *end != '\0') {
      return {};
    }
    bytes.push_back(static_cast<std::uint8_t>(value));
  }
  return bytes;
}

void printFrame(const nba::bus::CanFrame& frame) {
  std::ostringstream line;
  line << std::fixed << std::setprecision(6)
       << static_cast<double>(frame.timestamp_ns) / 1e9 << "  "
       << (frame.isExtended() ? "ext" : "std") << "  " << std::hex
       << std::uppercase << frame.id << std::dec << "  dlc="
       << static_cast<int>(frame.dlc) << "  ";
  for (std::uint8_t i = 0; i < frame.length(); ++i) {
    line << std::hex << std::uppercase << std::setw(2) << std::setfill('0')
         << static_cast<int>(frame.data[i]) << ' ';
  }
  std::cout << line.str() << '\n';
}

int commandList() {
  const auto interfaces = nba::bus::listCanInterfaces();
  if (interfaces.empty()) {
    std::cout << "no CAN interfaces found\n";
    return 0;
  }
  for (const auto& name : interfaces) {
    std::cout << name << '\n';
  }
  return 0;
}

int commandReceive(const std::string& interface, int seconds) {
  nba::drivers::SocketCanDriver driver;
  driver.setFrameHandler(printFrame);

  nba::bus::CanChannelConfig config;
  config.interface_name = interface;
  config.loopback = true;

  if (!driver.open(config)) {
    std::cerr << "open failed: " << driver.lastError() << '\n';
    return 2;
  }

  std::cout << "receiving on " << interface << " for " << seconds
            << " second(s)\n";
  std::this_thread::sleep_for(std::chrono::seconds(seconds));
  driver.close();
  return 0;
}

int commandSend(const std::string& interface, const std::string& id_text,
                const std::string& data_text, bool fd, bool brs) {
  char* end = nullptr;
  const unsigned long id = std::strtoul(id_text.c_str(), &end, 16);
  if (end == nullptr || *end != '\0') {
    std::cerr << "invalid id: " << id_text << '\n';
    return 2;
  }

  const auto bytes = parseHexBytes(data_text);
  if (!data_text.empty() && bytes.empty()) {
    std::cerr << "invalid data: " << data_text << '\n';
    return 2;
  }
  if (bytes.size() > (fd ? 64U : 8U)) {
    std::cerr << (fd ? "CAN FD payload must be at most 64 bytes\n"
                     : "classic CAN payload must be at most 8 bytes\n");
    return 2;
  }

  nba::drivers::SocketCanDriver driver;
  nba::bus::CanChannelConfig config;
  config.interface_name = interface;
  config.loopback = true;

  if (!driver.open(config)) {
    std::cerr << "open failed: " << driver.lastError() << '\n';
    return 2;
  }

  nba::bus::CanFrame frame;
  frame.id = static_cast<std::uint32_t>(id);
  frame.format = id > 0x7FF ? nba::bus::CanFormat::Extended
                            : nba::bus::CanFormat::Standard;
  frame.fd = fd;
  frame.bitrate_switch = brs;
  frame.dlc = static_cast<std::uint8_t>(bytes.size());
  for (std::size_t i = 0; i < bytes.size(); ++i) {
    frame.data[i] = bytes[i];
  }
  frame.direction = nba::bus::CanDirection::Tx;

  if (!driver.send(frame)) {
    std::cerr << "send failed: " << driver.lastError() << '\n';
    driver.close();
    return 3;
  }

  driver.close();
  std::cout << "sent\n";
  return 0;
}

}  // namespace

int main(int argc, char* argv[]) {
  if (argc < 2) {
    printUsage();
    return 1;
  }

  const std::string command = argv[1];
  if (command == "list") {
    return commandList();
  }
  if (command == "recv") {
    if (argc < 3) {
      printUsage();
      return 1;
    }
    const int seconds = argc >= 4 ? std::atoi(argv[3]) : 5;
    return commandReceive(argv[2], seconds > 0 ? seconds : 5);
  }
  if (command == "send") {
    std::vector<std::string> positional;
    bool fd = false;
    bool brs = false;
    for (int i = 2; i < argc; ++i) {
      const std::string argument = argv[i];
      if (argument == "--fd") {
        fd = true;
      } else if (argument == "--brs") {
        fd = true;
        brs = true;
      } else {
        positional.push_back(argument);
      }
    }
    if (positional.size() < 2) {
      printUsage();
      return 1;
    }
    const std::string data = positional.size() >= 3 ? positional[2] : "";
    return commandSend(positional[0], positional[1], data, fd, brs);
  }

  printUsage();
  return 1;
}
