#ifndef NBA_CORE_INCLUDE_NBA_REPLAY_REPLAY_H_
#define NBA_CORE_INCLUDE_NBA_REPLAY_REPLAY_H_

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <mutex>
#include <thread>
#include <vector>

#include "nba/bus/can_frame.h"
#include "nba/bus/frame_source.h"

namespace nba::replay {

// Replays a captured frame list at the original pace (or a multiple of it).
//
// Timestamps handed to the frame handler are relative to the first frame.
// stop() is safe to call from another thread and interrupts waits.
class Replay : public bus::IFrameSource {
 public:
  using FrameHandler = bus::IFrameSource::FrameHandler;
  using FinishedHandler = std::function<void()>;

  explicit Replay(std::vector<bus::CanFrame> frames);
  ~Replay() override;

  Replay(const Replay&) = delete;
  Replay& operator=(const Replay&) = delete;

  std::string name() const override { return "replay"; }
  void setFrameHandler(FrameHandler handler) override;
  void setFinishedHandler(FinishedHandler handler);

  // Playback speed, 1.0 is real time. Values <= 0 are treated as 1.0.
  void setSpeed(double speed);
  double speed() const { return speed_.load(); }

  // Start playback on a worker thread. If playback is paused, resumes it.
  // Returns false if already playing (and not paused) or nothing to replay.
  bool play();

  // Run playback on the calling thread. Useful for tests.
  void playBlocking();

  // Pause delivery without losing the current position.
  void pause();
  void resume();

  // Deliver one frame while paused, then stay paused.
  void step();

  // Drop the next frame without delivering it.
  void skip();

  void stop() override;

  bool isPlaying() const { return playing_.load(); }
  bool isPaused() const { return paused_.load(); }
  bool isRunning() const override { return playing_.load(); }
  std::size_t frameCount() const { return frames_.size(); }
  std::chrono::nanoseconds duration() const;

 private:
  void run();

  std::vector<bus::CanFrame> frames_;
  FrameHandler handler_;
  FinishedHandler finished_;
  std::atomic<double> speed_{1.0};

  std::atomic<bool> playing_{false};
  std::atomic<bool> paused_{false};
  std::atomic<bool> stop_requested_{false};
  std::atomic<bool> step_requested_{false};
  std::atomic<bool> skip_requested_{false};
  std::thread thread_;

  mutable std::mutex mutex_;
  std::condition_variable wake_;
  std::chrono::steady_clock::time_point pause_start_{};
  std::chrono::nanoseconds paused_total_{0};
};

}  // namespace nba::replay

#endif  // NBA_CORE_INCLUDE_NBA_REPLAY_REPLAY_H_
