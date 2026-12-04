// Write a trace with AscWriter and read it back.

#include <cstdio>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <string>
#include <vector>

#include "nba/io/asc_reader.h"
#include "nba/io/asc_writer.h"

int main() {
  const std::string root = NBA_REPO_ROOT;
  const std::string input = root + "/nba/tests/data/can_trace.asc";
  const std::string output = "asc_writer_test_output.asc";

  std::vector<nba::bus::CanFrame> original;
  std::string error;
  if (!nba::io::loadAsc(input, original, &error)) {
    std::cerr << "read: " << error << '\n';
    return 1;
  }

  // Add a CAN FD frame to exercise the CANFD line format.
  nba::bus::CanFrame fd;
  fd.timestamp_ns = original.back().timestamp_ns + 1000000ULL;
  fd.id = 0x456;
  fd.fd = true;
  fd.bitrate_switch = true;
  fd.error_state_indicator = true;
  fd.dlc = 16;
  for (std::uint8_t i = 0; i < fd.dlc; ++i) {
    fd.data[i] = i;
  }
  original.push_back(fd);

  nba::io::AscWriter writer;
  if (!writer.start(output, &error)) {
    std::cerr << "start: " << error << '\n';
    return 2;
  }
  for (const auto& frame : original) {
    if (!writer.write(frame, &error)) {
      std::cerr << "write: " << error << '\n';
      return 3;
    }
  }
  writer.stop();

  std::vector<nba::bus::CanFrame> written;
  if (!nba::io::loadAsc(output, written, &error)) {
    std::cerr << "re-read: " << error << '\n';
    std::remove(output.c_str());
    return 4;
  }
  std::remove(output.c_str());

  if (written.size() != original.size()) {
    std::cerr << "count mismatch: " << written.size() << " vs "
              << original.size() << '\n';
    return 5;
  }

  const std::uint64_t original_base = original.front().timestamp_ns;
  const std::uint64_t written_base = written.front().timestamp_ns;
  for (std::size_t i = 0; i < original.size(); ++i) {
    const auto& a = original[i];
    const auto& b = written[i];
    if (a.id != b.id || a.isExtended() != b.isExtended() ||
        a.direction != b.direction || a.remote != b.remote ||
        a.fd != b.fd || a.bitrate_switch != b.bitrate_switch ||
        a.error_state_indicator != b.error_state_indicator ||
        a.channel != b.channel || a.dlc != b.dlc ||
        std::memcmp(a.data.data(), b.data.data(), a.dlc) != 0) {
      std::cerr << "frame " << i << " differs\n";
      return 6;
    }
    const std::uint64_t at = a.timestamp_ns - original_base;
    const std::uint64_t bt = b.timestamp_ns - written_base;
    const std::uint64_t delta = at > bt ? at - bt : bt - at;
    if (delta > 1000) {  // microseconds are written with 6 decimals
      std::cerr << "timestamp " << i << " differs by " << delta << " ns\n";
      return 7;
    }
  }

  return 0;
}
