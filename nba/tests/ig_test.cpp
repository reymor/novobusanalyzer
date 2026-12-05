// Verify CAN IG signal packing against the database decoder.

#include <cstdint>
#include <cstring>
#include <iostream>
#include <string>

#include "nba/ig/ig.h"

int main() {
  nba::db::Database database;
  std::string error;
  if (!nba::db::loadDbf(std::string(NBA_REPO_ROOT) +
                            "/Examples/TestAutomation/CAN_Database.dbf",
                        database, &error)) {
    std::cerr << "database: " << error << '\n';
    return 1;
  }
  if (database.messages.empty() ||
      database.messages[0].signal_list.size() < 2) {
    std::cerr << "unexpected database\n";
    return 2;
  }

  const nba::db::Message& source = database.messages[0];
  nba::ig::Message message = nba::ig::fromDatabase(source);
  if (message.id != 123 || message.signals.size() != 2) {
    std::cerr << "unexpected IG message\n";
    return 3;
  }

  message.signals[0].raw = 10;
  message.signals[1].raw = 2000;
  nba::ig::pack(message);

  nba::bus::CanFrame frame = nba::ig::toFrame(message);
  if (frame.data[0] != 10 || frame.data[1] != 0xD0 || frame.data[2] != 0x07) {
    std::cerr << "unexpected packed payload\n";
    return 4;
  }

  std::uint64_t raw = 0;
  double physical = 0.0;
  if (!nba::db::decodeSignal(source.signal_list[0], frame, &raw, &physical) ||
      raw != 10 || physical != 2.5) {
    std::cerr << "Voltage decode mismatch\n";
    return 5;
  }
  if (!nba::db::decodeSignal(source.signal_list[1], frame, &raw, &physical) ||
      raw != 2000 || physical != 1000.0) {
    std::cerr << "RPM decode mismatch\n";
    return 6;
  }

  message.signals[0].generator = nba::ig::Generator::Increment;
  message.signals[0].step = 5;
  nba::ig::applyGenerators(message);
  nba::ig::pack(message);
  frame = nba::ig::toFrame(message);
  if (!nba::db::decodeSignal(source.signal_list[0], frame, &raw, &physical) ||
      raw != 15 || physical != 3.75) {
    std::cerr << "generator mismatch\n";
    return 7;
  }

  return 0;
}
