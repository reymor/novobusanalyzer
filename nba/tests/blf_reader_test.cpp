// Compare the BLF reader with the ASC reader over the same generated trace.

#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <string>
#include <vector>

#include "nba/io/asc_reader.h"
#include "nba/io/blf_reader.h"

int main() {
  const std::string root = NBA_REPO_ROOT;
  const std::string asc_path = root + "/nba/tests/data/can_trace.asc";
  const std::string blf_path = root + "/nba/tests/data/can_trace.blf";

  std::vector<nba::bus::CanFrame> asc_frames;
  std::vector<nba::bus::CanFrame> blf_frames;
  std::string error;

  if (!nba::io::loadAsc(asc_path, asc_frames, &error)) {
    std::cerr << "ASC: " << error << '\n';
    return 1;
  }
  if (!nba::io::loadBlf(blf_path, blf_frames, &error)) {
    std::cerr << "BLF: " << error << '\n';
    return 2;
  }
  if (asc_frames.size() != blf_frames.size()) {
    std::cerr << "frame count mismatch: " << asc_frames.size() << " vs "
              << blf_frames.size() << '\n';
    return 3;
  }
  if (blf_frames.empty()) {
    std::cerr << "no frames\n";
    return 4;
  }

  const std::uint64_t asc_base = asc_frames.front().timestamp_ns;
  const std::uint64_t blf_base = blf_frames.front().timestamp_ns;

  for (std::size_t i = 0; i < asc_frames.size(); ++i) {
    const auto& asc = asc_frames[i];
    const auto& blf = blf_frames[i];
    if (asc.id != blf.id || asc.isExtended() != blf.isExtended() ||
        asc.dlc != blf.dlc || asc.remote != blf.remote ||
        std::memcmp(asc.data.data(), blf.data.data(), asc.dlc) != 0) {
      std::cerr << "frame " << i << " differs\n";
      return 5;
    }

    const std::uint64_t asc_time = asc.timestamp_ns - asc_base;
    const std::uint64_t blf_time = blf.timestamp_ns - blf_base;
    const std::uint64_t delta =
        asc_time > blf_time ? asc_time - blf_time : blf_time - asc_time;
    // BLF timestamps may be quantised to 10 microseconds.
    if (delta > 10000) {
      std::cerr << "timestamp " << i << " differs by " << delta << " ns\n";
      return 6;
    }
  }

  return 0;
}
