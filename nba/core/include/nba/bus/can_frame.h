#ifndef NBA_CORE_INCLUDE_NBA_BUS_CAN_FRAME_H_
#define NBA_CORE_INCLUDE_NBA_BUS_CAN_FRAME_H_

#include <array>
#include <cstdint>

namespace nba::bus {

enum class CanFormat : std::uint8_t {
  Standard = 0,
  Extended = 1,
};

enum class CanDirection : std::uint8_t {
  Rx = 0,
  Tx = 1,
};

// A single CAN frame. The payload is fixed at the CAN FD maximum so the same
// struct can carry classic CAN and CAN FD frames. Only the first `dlc` bytes
// are meaningful.
struct CanFrame {
  std::uint64_t timestamp_ns = 0;  // CLOCK_MONOTONIC where available
  std::uint32_t id = 0;
  CanFormat format = CanFormat::Standard;
  CanDirection direction = CanDirection::Rx;
  std::uint8_t channel = 0;
  std::uint8_t dlc = 0;
  std::array<std::uint8_t, 64> data{};
  bool fd = false;
  bool bitrate_switch = false;
  bool error_state_indicator = false;
  bool error = false;
  bool remote = false;

  bool isExtended() const { return format == CanFormat::Extended; }

  // Number of valid payload bytes, clamped to the storage size.
  std::uint8_t length() const { return dlc > data.size() ? data.size() : dlc; }
};

}  // namespace nba::bus

#endif  // NBA_CORE_INCLUDE_NBA_BUS_CAN_FRAME_H_
