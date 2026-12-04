// Parse the repository's DBF examples and decode signals from a frame.

#include <cmath>
#include <cstdint>
#include <iostream>
#include <string>

#include "nba/db/database.h"

namespace {

int fail(const std::string& message) {
  std::cerr << message << '\n';
  return 1;
}

}  // namespace

int main() {
  const std::string root = NBA_REPO_ROOT;

  nba::db::Database database;
  std::string error;
  const std::string path =
      root + "/Examples/TestAutomation/CAN_Database.dbf";
  if (!nba::db::loadDbf(path, database, &error)) {
    return fail("loadDbf failed: " + error);
  }

  if (database.messages.size() != 1) {
    return fail("expected one message");
  }
  const auto& message = database.messages[0];
  if (message.name != "msg123" || message.id != 123 || message.extended ||
      message.dlc != 8 || message.signal_list.size() != 2) {
    return fail("unexpected message definition");
  }

  const auto& voltage = message.signal_list[0];
  if (voltage.name != "Voltage" || voltage.length != 8 ||
      voltage.start_bit != 0 || voltage.byte_order != nba::db::ByteOrder::Intel ||
      voltage.type != nba::db::SignalType::Unsigned) {
    return fail("unexpected Voltage signal");
  }
  if (std::fabs(voltage.scale - 0.25) > 1e-12 ||
      std::fabs(voltage.offset - 0.0) > 1e-12 || voltage.unit != "V") {
    return fail("unexpected Voltage scaling or unit");
  }

  const auto& rpm = message.signal_list[1];
  if (rpm.name != "RPM" || rpm.length != 16 || rpm.start_bit != 8) {
    return fail("unexpected RPM signal");
  }
  if (std::fabs(rpm.scale - 0.5) > 1e-12 ||
      std::fabs(rpm.offset - 0.0) > 1e-12 || rpm.unit != "1/s") {
    return fail("unexpected RPM scaling or unit");
  }

  nba::bus::CanFrame frame;
  frame.dlc = 8;
  frame.data[0] = 10;
  frame.data[1] = 0xD0;  // 2000 little endian
  frame.data[2] = 0x07;

  std::uint64_t raw = 0;
  double physical = 0.0;
  if (!nba::db::decodeSignal(voltage, frame, &raw, &physical) || raw != 10 ||
      std::fabs(physical - 2.5) > 1e-12) {
    return fail("Voltage decode mismatch");
  }
  if (!nba::db::decodeSignal(rpm, frame, &raw, &physical) || raw != 2000 ||
      std::fabs(physical - 1000.0) > 1e-12) {
    return fail("RPM decode mismatch");
  }

  // Value descriptions.
  nba::db::Database described;
  const std::string described_path =
      root +
      "/Tests/AutoIt/Module_AutomationV2/TestData/testDBE_05.dbf";
  if (!nba::db::loadDbf(described_path, described, &error)) {
    return fail("described loadDbf failed: " + error);
  }
  if (described.messages.empty() || described.messages[0].signal_list.empty() ||
      described.messages[0].signal_list[0].descriptions.empty()) {
    return fail("value description was not parsed");
  }
  const auto& description =
      described.messages[0].signal_list[0].descriptions[0];
  if (description.text != "Desc1" || description.value != 1) {
    return fail("unexpected value description");
  }

  return 0;
}
