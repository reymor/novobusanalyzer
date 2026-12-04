// Verify frame order and elapsed time of the replay engine.

#include <chrono>
#include <cstdint>
#include <functional>
#include <iostream>
#include <thread>
#include <vector>

#include "nba/replay/replay.h"

namespace {

bool waitFor(const std::function<bool()>& predicate, int timeout_ms = 2000) {
  const auto deadline =
      std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout_ms);
  while (std::chrono::steady_clock::now() < deadline) {
    if (predicate()) {
      return true;
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
  }
  return predicate();
}

std::vector<nba::bus::CanFrame> makeFrames(int count, std::uint64_t step_ns) {
  std::vector<nba::bus::CanFrame> frames(static_cast<std::size_t>(count));
  for (int i = 0; i < count; ++i) {
    frames[static_cast<std::size_t>(i)].id =
        static_cast<std::uint32_t>(0x100 + i);
    frames[static_cast<std::size_t>(i)].dlc = 1;
    frames[static_cast<std::size_t>(i)].timestamp_ns =
        static_cast<std::uint64_t>(i) * step_ns;
  }
  return frames;
}

}  // namespace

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

  // Pause/resume.
  {
    nba::replay::Replay paused(makeFrames(6, 50000000ULL));
    int count = 0;
    paused.setFrameHandler([&](const nba::bus::CanFrame&) { ++count; });
    if (!paused.play()) {
      std::cerr << "pause test could not start\n";
      return 10;
    }
    if (!waitFor([&]() { return count >= 1; })) {
      std::cerr << "pause test did not deliver the first frame\n";
      return 11;
    }
    paused.pause();
    const int frozen = count;
    std::this_thread::sleep_for(std::chrono::milliseconds(150));
    if (count != frozen) {
      std::cerr << "frames were delivered while paused\n";
      return 12;
    }
    paused.resume();
    if (!waitFor([&]() { return !paused.isPlaying(); })) {
      std::cerr << "pause test did not finish\n";
      return 13;
    }
    if (count != 6) {
      std::cerr << "pause test lost frames: " << count << '\n';
      return 14;
    }
  }

  // Step and skip while paused.
  {
    nba::replay::Replay controlled(makeFrames(4, 100000000ULL));
    std::vector<std::uint32_t> delivered;
    controlled.setFrameHandler([&](const nba::bus::CanFrame& frame) {
      delivered.push_back(frame.id);
    });
    if (!controlled.play()) {
      std::cerr << "step test could not start\n";
      return 20;
    }
    if (!waitFor([&]() { return delivered.size() >= 1; })) {
      return 21;
    }
    controlled.pause();
    const std::size_t afterFirst = delivered.size();

    controlled.skip();
    std::this_thread::sleep_for(std::chrono::milliseconds(30));
    if (delivered.size() != afterFirst) {
      std::cerr << "skip delivered a frame\n";
      return 22;
    }

    controlled.step();
    if (!waitFor([&]() { return delivered.size() == afterFirst + 1; })) {
      std::cerr << "step did not deliver a frame\n";
      return 23;
    }
    if (!controlled.isPaused()) {
      std::cerr << "step left playback running\n";
      return 24;
    }
    // The first frame was delivered, the second was skipped, so the step
    // delivers the third frame (0x102).
    if (delivered.back() != 0x102) {
      std::cerr << "skip/step delivered the wrong frame\n";
      return 25;
    }

    controlled.resume();
    if (!waitFor([&]() { return !controlled.isPlaying(); })) {
      return 26;
    }
    if (delivered.size() != 3) {
      std::cerr << "unexpected step/skip total: " << delivered.size() << '\n';
      return 27;
    }
  }

  return 0;
}
