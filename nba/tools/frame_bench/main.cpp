// Throughput benchmark for FrameTableModel.
//
// Measures append rate and formatting rate. Pass a DBF path to include signal
// decoding in the formatting measurement.

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QString>

#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <string>

#include "FrameTableModel.h"
#include "nba/db/database.h"

int main(int argc, char* argv[]) {
  QCoreApplication app(argc, argv);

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

  FrameTableModel model;
  model.setMaximumRows(static_cast<std::size_t>(count > 0 ? count : 1));
  if (database_path != nullptr) {
    model.setDatabase(&database);
  }

  QElapsedTimer timer;
  timer.start();
  for (int i = 0; i < count; ++i) {
    nba::bus::CanFrame frame;
    frame.timestamp_ns = static_cast<std::uint64_t>(i) * 1000ULL;
    frame.channel = static_cast<std::uint8_t>((i % 2) + 1);
    frame.id = (i % 4 == 0) ? 0x7B : static_cast<std::uint32_t>(0x100 + (i % 16));
    frame.dlc = 8;
    for (std::uint8_t b = 0; b < frame.dlc; ++b) {
      frame.data[b] = static_cast<std::uint8_t>((i * 7) + b);
    }
    model.appendFrame(frame);
  }
  const double append_ms = static_cast<double>(timer.nsecsElapsed()) / 1e6;

  timer.restart();
  std::size_t characters = 0;
  for (int row = 0; row < model.rowCount(); ++row) {
    for (int column = 0; column < model.columnCount(); ++column) {
      const QVariant value = model.data(model.index(row, column));
      characters += static_cast<std::size_t>(value.toString().size());
    }
  }
  const double format_ms = static_cast<double>(timer.nsecsElapsed()) / 1e6;

  const double append_rate =
      append_ms > 0.0 ? static_cast<double>(count) / (append_ms / 1000.0) : 0.0;
  const double cells =
      static_cast<double>(model.rowCount()) * model.columnCount();
  const double format_rate =
      format_ms > 0.0 ? cells / (format_ms / 1000.0) : 0.0;

  std::cout << count << " frames\n";
  std::cout << "append:   " << append_ms << " ms (" << append_rate
            << " frames/s)\n";
  std::cout << "format:   " << format_ms << " ms (" << format_rate
            << " cells/s, " << characters << " characters)\n";
  std::cout << "retained: " << model.rowCount() << " rows\n";
  return 0;
}
