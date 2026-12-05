#include "nba/ig/ig.h"

namespace nba::ig {

Message fromDatabase(const nba::db::Message& message) {
  Message result;
  result.name = message.name;
  result.id = message.id;
  result.extended = message.extended;
  result.dlc = message.dlc;
  result.channel = 1;
  result.trigger = Trigger::Manual;
  result.signals.reserve(message.signal_list.size());
  for (const auto& source : message.signal_list) {
    Signal signal;
    signal.name = source.name;
    signal.start_bit = source.start_bit;
    signal.length = source.length;
    signal.byte_order = source.byte_order;
    signal.scale = source.scale;
    signal.offset = source.offset;
    signal.unit = source.unit;
    signal.signed_value = source.isSigned();
    signal.raw = 0;
    signal.step = 1;
    signal.generator = Generator::None;
    result.signals.push_back(std::move(signal));
  }
  return result;
}

void applyGenerators(Message& message) {
  for (auto& signal : message.signals) {
    if (signal.generator == Generator::Increment) {
      signal.raw += signal.step;
    }
  }
}

void pack(Message& message) {
  if (message.signals.empty()) {
    return;
  }
  message.data.fill(0);

  const std::uint32_t max_bits =
      static_cast<std::uint32_t>(message.dlc) * 8U;
  for (const auto& signal : message.signals) {
    if (signal.byte_order != nba::db::ByteOrder::Intel ||
        signal.length == 0 || signal.length > 64) {
      continue;
    }
    if (static_cast<std::uint32_t>(signal.start_bit) + signal.length >
        max_bits) {
      continue;
    }

    std::uint64_t raw = signal.raw;
    if (signal.length < 64) {
      raw &= (1ULL << signal.length) - 1ULL;
    }
    for (std::uint16_t i = 0; i < signal.length; ++i) {
      if ((raw & (1ULL << i)) == 0) {
        continue;
      }
      const std::uint32_t bit = signal.start_bit + i;
      message.data[bit / 8] |= static_cast<std::uint8_t>(1U << (bit % 8));
    }
  }
}

nba::bus::CanFrame toFrame(const Message& message) {
  nba::bus::CanFrame frame;
  frame.id = message.id;
  frame.format = message.extended ? nba::bus::CanFormat::Extended
                                  : nba::bus::CanFormat::Standard;
  frame.channel = message.channel;
  frame.dlc = message.dlc > 64 ? 64 : message.dlc;
  frame.data = message.data;
  frame.direction = nba::bus::CanDirection::Tx;
  return frame;
}

}  // namespace nba::ig
