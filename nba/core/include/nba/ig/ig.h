#ifndef NBA_CORE_INCLUDE_NBA_IG_IG_H_
#define NBA_CORE_INCLUDE_NBA_IG_IG_H_

#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "nba/bus/can_frame.h"
#include "nba/db/database.h"

namespace nba::ig {

enum class Trigger {
  Manual = 0,
  Periodic = 1,
};

enum class Generator {
  None = 0,
  Increment = 1,
};

struct Signal {
  std::string name;
  std::uint16_t start_bit = 0;
  std::uint16_t length = 0;
  nba::db::ByteOrder byte_order = nba::db::ByteOrder::Intel;
  double scale = 1.0;
  double offset = 0.0;
  std::string unit;
  bool signed_value = false;
  std::uint64_t raw = 0;
  std::uint64_t step = 1;
  Generator generator = Generator::None;
};

struct Message {
  bool enabled = false;
  Trigger trigger = Trigger::Manual;
  std::uint32_t period_ms = 10;
  std::string name;
  std::uint32_t id = 0;
  bool extended = false;
  std::uint8_t channel = 1;
  std::uint8_t dlc = 8;
  std::array<std::uint8_t, 64> data{};
  std::vector<Signal> signals;
  std::uint64_t last_send_ms = 0;
  std::uint64_t last_error_ms = 0;
};

// Build an interactive-generator message from a database message.
Message fromDatabase(const nba::db::Message& message);

// Apply Increment generators to raw values (called before a periodic send).
void applyGenerators(Message& message);

// Pack Intel signal raw values into the message data. Messages without
// signals keep their edited data bytes.
void pack(Message& message);

nba::bus::CanFrame toFrame(const Message& message);

}  // namespace nba::ig

#endif  // NBA_CORE_INCLUDE_NBA_IG_IG_H_
