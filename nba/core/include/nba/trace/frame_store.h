#ifndef NBA_CORE_INCLUDE_NBA_TRACE_FRAME_STORE_H_
#define NBA_CORE_INCLUDE_NBA_TRACE_FRAME_STORE_H_

#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <mutex>
#include <string>
#include <vector>

#include "nba/bus/can_frame.h"
#include "nba/db/database.h"

namespace nba::trace {

// Thread-safe hand-off between frame producers (drivers, replay) and the UI.
//
// Producers call push() from their own thread. The UI calls drain() once per
// frame, then reads size()/at(). Formatting and signal decoding happen only
// for the rows the UI actually displays.
class FrameStore {
 public:
  void push(const bus::CanFrame& frame);
  // Move pending frames into the visible ring buffer. `on_frame`, when set,
  // is called for each new frame before it is stored (used for logging).
  void drain(const std::function<void(const bus::CanFrame&)>& on_frame = {});

  void clear();

  void setDatabase(const db::Database* database) { database_ = database; }
  void setMaximumRows(std::size_t maximum) { maximum_rows_ = maximum; }

  std::size_t size() const { return frames_.size(); }
  const bus::CanFrame& at(std::size_t index) const { return frames_[index]; }
  std::uint64_t totalFrames() const { return total_frames_; }

  std::string formatTime(std::size_t index) const;
  std::string formatId(std::size_t index) const;
  std::string formatData(std::size_t index) const;
  std::string formatSignals(std::size_t index) const;
  const db::Message* message(std::size_t index) const;

 private:
  std::deque<bus::CanFrame> frames_;
  std::vector<bus::CanFrame> pending_;
  std::mutex mutex_;

  const db::Database* database_ = nullptr;
  std::size_t maximum_rows_ = 200000;
  std::uint64_t total_frames_ = 0;
};

}  // namespace nba::trace

#endif  // NBA_CORE_INCLUDE_NBA_TRACE_FRAME_STORE_H_
