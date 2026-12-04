#ifndef NBA_CORE_INCLUDE_NBA_DB_DATABASE_H_
#define NBA_CORE_INCLUDE_NBA_DB_DATABASE_H_

#include <cstdint>
#include <string>
#include <vector>

#include "nba/bus/can_frame.h"

namespace nba::db {

enum class ByteOrder : std::uint8_t {
  Intel = 0,     // little endian, LSB first
  Motorola = 1,  // big endian, MSB first
};

enum class SignalType : std::uint8_t {
  Bool = 0,
  Signed,
  Unsigned,
  Float,
  Double,
  Int64,
  Uint64,
};

struct ValueDescription {
  std::string text;
  std::int64_t value = 0;
};

struct Signal {
  std::string name;
  std::uint16_t length = 0;     // number of bits
  std::uint16_t start_bit = 0;  // absolute bit offset from the start of frame
  ByteOrder byte_order = ByteOrder::Intel;
  SignalType type = SignalType::Unsigned;
  std::int64_t minimum = 0;
  std::uint64_t maximum = 0;
  double offset = 0.0;
  double scale = 1.0;
  std::string unit;
  std::string receiver;
  std::string multiplex;
  std::vector<ValueDescription> descriptions;

  bool isSigned() const {
    return type == SignalType::Signed || type == SignalType::Int64;
  }
};

struct Message {
  std::string name;
  std::uint32_t id = 0;
  bool extended = false;
  std::uint8_t dlc = 0;
  std::string transmitter;
  std::vector<Signal> signal_list;
};

struct Database {
  std::string protocol;
  std::string version;
  std::string tool_version;
  std::vector<Message> messages;

  const Message* findById(std::uint32_t id, bool extended) const;
};

// Parse a BUSMASTER text database (.dbf). Returns false and fills `error`
// with a line-numbered message on failure. `out` is only modified on success.
bool loadDbf(const std::string& path, Database& out,
             std::string* error = nullptr);

// Extract the raw and scaled value of a signal from a frame.
//
// `raw` receives the unsigned bit pattern, sign-extended for signed signals.
// `physical` receives raw * scale + offset. Returns false when the signal does
// not fit in the frame or uses an unsupported encoding.
bool decodeSignal(const Signal& signal, const bus::CanFrame& frame,
                  std::uint64_t* raw, double* physical);

}  // namespace nba::db

#endif  // NBA_CORE_INCLUDE_NBA_DB_DATABASE_H_
