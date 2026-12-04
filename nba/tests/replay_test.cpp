// Verify frame order and elapsed time of the replay engine.

#include <chrono>
#include <cstdint>
#include <iostream>
#include <vector>

#include "nba/replay/replay.h"

int main() {
  std::vector<nba::bus::CanFrame> frames(4);
  for (std::size_t i = 0; i < frames.size(); ++i) {
    frames[i].id = static_cast<std::uint32_t>(0x100 + i);
    frames[i].dlc = 1;
    frames[i].data[0] = static_cast<std::uint8_t>(i);
    frames[i].timestamp_ns = i * 10000000ULL;  // 10 ms apart
  }

  nba::replay::Replay replay(frames);

  nba::bus::IFrameSource* source = &replay;
  if (source->name() != "replay" || source->isRunning()) {
    std::cerr << "unexpected source state before playback\n";
    return 6;
  }

  std::vector<std::uint32_t> ids;
  std::uint64_t last_relative = 0;
  replay.setFrameHandler([&](const nba::bus::CanFrame& frame) {
    ids.push_back(frame.id);
    last_relative = frame.timestamp_ns;
  });

  const auto started = std::chrono::steady_clock::now();
  replay.playBlocking();
  const auto elapsed = std::chrono::steady_clock::now() - started;

  if (ids.size() != frames.size()) {
    std::cerr << "expected " << frames.size() << " frames, got " << ids.size()
              << '\n';
    return 1;
  }
  for (std::size_t i = 0; i < ids.size(); ++i) {
    if (ids[i] != 0x100 + i) {
      std::cerr << "wrong order at " << i << '\n';
      return 2;
    }
  }
  if (last_relative != 30000000ULL) {
    std::cerr << "timestamps were not made relative\n";
    return 3;
  }

  const auto elapsed_ms =
      std::chrono::duration_cast<std::chrono::milliseconds>(elapsed).count();
  if (elapsed_ms < 25 || elapsed_ms > 500) {
    std::cerr << "unexpected replay duration: " << elapsed_ms << " ms\n";
    return 4;
  }

  // A faster replay should finish sooner.
  nba::replay::Replay fast(frames);
  fast.setSpeed(4.0);
  const auto fast_started = std::chrono::steady_clock::now();
  fast.playBlocking();
  const auto fast_elapsed =
      std::chrono::duration_cast<std::chrono::milliseconds>(
          std::chrono::steady_clock::now() - fast_started)
          .count();
  if (fast_elapsed > elapsed_ms) {
    std::cerr << "faster replay took longer\n";
    return 5;
  }

  return 0;
}
