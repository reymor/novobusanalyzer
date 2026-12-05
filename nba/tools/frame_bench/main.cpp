// Throughput benchmark for the portable frame store.
//
// Measures append rate and formatting rate. Pass a DBF path to include signal
// decoding in the formatting measurement.

#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <string>

#include "nba/db/database.h"
#include "nba/trace/frame_store.h"

int main(int argc, char* argv[]) {
  const int count = argc > 1 ? std::atoi(argv[1]) : 100000;
  const char* database_path = argc > 2 ? argv[2] : nullptr;

  nba::db::Database database;
  if (database_path != nullptr) {
    std::string error;
    if (!nba::db::loadDbf(database_path, database, &error)) {
      std::cerr << "database: " << error << '\n';
      return 1;
    }
  }

  nba::trace::FrameStore store;
  store.setMaximumRows(static_cast<std::size_t>(count > 0 ? count : 1));
  if (database_path != nullptr) {
    store.setDatabase(&database);
  }

  const auto append_started = std::chrono::steady_clock::now();
  for (int i = 0; i < count; ++i) {
    nba::bus::CanFrame frame;
    frame.timestamp_ns = static_cast<std::uint64_t>(i) * 1000ULL;
    frame.channel = static_cast<std::uint8_t>((i % 2) + 1);
    frame.id = (i % 4 == 0) ? 0x7B
                            : static_cast<std::uint32_t>(0x100 + (i % 16));
    frame.dlc = 8;
    for (std::uint8_t b = 0; b < frame.dlc; ++b) {
      frame.data[b] = static_cast<std::uint8_t>((i * 7) + b);
    }
    store.push(frame);
    if ((i & 1023) == 1023) {
      store.drain();
    }
  }
  store.drain();
  const double append_ms =
      std::chrono::duration<double, std::milli>(
          std::chrono::steady_clock::now() - append_started)
          .count();

  const auto format_started = std::chrono::steady_clock::now();
  std::size_t characters = 0;
  for (std::size_t row = 0; row < store.size(); ++row) {
    characters += store.formatTime(row).size();
    characters += store.formatId(row).size();
    characters += store.formatData(row).size();
    characters += store.formatSignals(row).size();
  }
  const double format_ms =
      std::chrono::duration<double, std::milli>(
          std::chrono::steady_clock::now() - format_started)
          .count();

  const double append_rate =
      append_ms > 0.0 ? static_cast<double>(count) / (append_ms / 1000.0) : 0.0;
  const double format_rate =
      format_ms > 0.0 ? static_cast<double>(store.size()) / (format_ms / 1000.0)
                      : 0.0;

  std::cout << count << " frames\n";
  std::cout << "append:   " << append_ms << " ms (" << append_rate
            << " frames/s)\n";
  std::cout << "format:   " << format_ms << " ms (" << format_rate
            << " rows/s, " << characters << " characters)\n";
  std::cout << "retained: " << store.size() << " rows\n";
  return 0;
}
