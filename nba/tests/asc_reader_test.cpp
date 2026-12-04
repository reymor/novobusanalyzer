// Read the generated trace and the repository's ASC sample.

#include <algorithm>
#include <cstdint>
#include <iostream>
#include <string>

#include "nba/io/asc_reader.h"

int main() {
  const std::string root = NBA_REPO_ROOT;

  std::vector<nba::bus::CanFrame> frames;
  std::string error;
  const std::string generated = root + "/nba/tests/data/can_trace.asc";
  if (!nba::io::loadAsc(generated, frames, &error)) {
    std::cerr << "generated trace: " << error << '\n';
    return 1;
  }
  if (frames.size() != 606) {
    std::cerr << "expected 606 frames, got " << frames.size() << '\n';
    return 2;
  }
  if (frames.front().id != 123 || frames.front().isExtended() ||
      frames.front().dlc != 8) {
    std::cerr << "unexpected first frame\n";
    return 3;
  }
  bool saw_extended = false;
  std::uint8_t min_channel = 255;
  std::uint8_t max_channel = 0;
  for (const auto& frame : frames) {
    saw_extended = saw_extended || frame.isExtended();
    min_channel = std::min(min_channel, frame.channel);
    max_channel = std::max(max_channel, frame.channel);
  }
  if (!saw_extended || min_channel == max_channel) {
    std::cerr << "expected extended ids and two channels\n";
    return 4;
  }

  std::vector<nba::bus::CanFrame> repo_frames;
  const std::string repo_path =
      root +
      "/Tests/AutoIt/Module_AutomationV2/TestData/FormatConvASC2LOG.asc";
  if (!nba::io::loadAsc(repo_path, repo_frames, &error)) {
    std::cerr << "repo trace: " << error << '\n';
    return 5;
  }
  if (repo_frames.empty()) {
    std::cerr << "repo trace produced no frames\n";
    return 6;
  }
  if (repo_frames.front().id != 0x124) {
    std::cerr << "unexpected repo first id\n";
    return 7;
  }

  return 0;
}
