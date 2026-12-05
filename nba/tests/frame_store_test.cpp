// Verify the shared frame store and its dB-backed formatting.

#include <cstring>
#include <iostream>
#include <string>

#include "nba/trace/frame_store.h"

int main() {
  nba::trace::FrameStore store;
  store.setMaximumRows(2);

  nba::bus::CanFrame first;
  first.id = 0x123;
  first.dlc = 3;
  first.data[0] = 0x11;
  first.data[1] = 0x22;
  first.data[2] = 0x33;
  first.timestamp_ns = 1500000;
  store.push(first);
  store.push(first);
  store.push(first);
  store.drain();

  if (store.size() != 2 || store.totalFrames() != 3) {
    std::cerr << "unexpected store size\n";
    return 1;
  }
  if (store.formatId(0) != "0x123" || store.formatData(0) != "11 22 33" ||
      store.formatTime(0) != "0.001500") {
    std::cerr << "formatting mismatch: " << store.formatId(0) << " / "
              << store.formatData(0) << " / " << store.formatTime(0) << '\n';
    return 2;
  }

  // Signal decoding through the example database.
  nba::db::Database database;
  std::string error;
  if (!nba::db::loadDbf(std::string(NBA_REPO_ROOT) +
                            "/Examples/TestAutomation/CAN_Database.dbf",
                        database, &error)) {
    std::cerr << "database: " << error << '\n';
    return 3;
  }

  nba::trace::FrameStore decoded;
  decoded.setDatabase(&database);
  nba::bus::CanFrame frame;
  frame.id = 123;
  frame.dlc = 8;
  frame.data[0] = 10;
  frame.data[1] = 0xD0;
  frame.data[2] = 0x07;
  decoded.push(frame);
  decoded.drain();

  const std::string signals = decoded.formatSignals(0);
  if (signals.find("Voltage=2.5 V") == std::string::npos ||
      signals.find("RPM=1000 1/s") == std::string::npos) {
    std::cerr << "unexpected signals: " << signals << '\n';
    return 4;
  }

  decoded.clear();
  if (decoded.size() != 0 || decoded.totalFrames() != 0) {
    std::cerr << "clear failed\n";
    return 5;
  }
  return 0;
}
