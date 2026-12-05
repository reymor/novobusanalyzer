#include "nba/trace/frame_store.h"

#include <cstdio>
#include <cstring>
#include <utility>

namespace nba::trace {

void FrameStore::push(const bus::CanFrame& frame) {
  std::lock_guard<std::mutex> lock(mutex_);
  pending_.push_back(frame);
}

void FrameStore::drain(
    const std::function<void(const bus::CanFrame&)>& on_frame) {
  std::vector<bus::CanFrame> batch;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    batch.swap(pending_);
  }
  if (batch.empty()) {
    return;
  }

  for (const auto& frame : batch) {
    if (on_frame) {
      on_frame(frame);
    }
    frames_.push_back(frame);
  }
  total_frames_ += batch.size();
  while (frames_.size() > maximum_rows_) {
    frames_.pop_front();
  }
}

void FrameStore::clear() {
  std::lock_guard<std::mutex> lock(mutex_);
  frames_.clear();
  pending_.clear();
  total_frames_ = 0;
}

std::string FrameStore::formatTime(std::size_t index) const {
  char buffer[32];
  std::snprintf(buffer, sizeof(buffer), "%.6f",
                static_cast<double>(frames_[index].timestamp_ns) / 1e9);
  return buffer;
}

std::string FrameStore::formatId(std::size_t index) const {
  const auto& frame = frames_[index];
  char buffer[24];
  std::snprintf(buffer, sizeof(buffer), "0x%0*X",
                frame.isExtended() ? 8 : 3, frame.id);
  return buffer;
}

std::string FrameStore::formatData(std::size_t index) const {
  const auto& frame = frames_[index];
  std::string text;
  char byte[4];
  for (std::uint8_t i = 0; i < frame.length(); ++i) {
    if (i != 0) {
      text.push_back(' ');
    }
    std::snprintf(byte, sizeof(byte), "%02X", frame.data[i]);
    text += byte;
  }
  return text;
}

const db::Message* FrameStore::message(std::size_t index) const {
  if (database_ == nullptr) {
    return nullptr;
  }
  const auto& frame = frames_[index];
  return database_->findById(frame.id, frame.isExtended());
}

std::string FrameStore::formatSignals(std::size_t index) const {
  const db::Message* definition = message(index);
  if (definition == nullptr) {
    return {};
  }

  const auto& frame = frames_[index];
  std::string text;
  for (const auto& signal : definition->signal_list) {
    std::uint64_t raw = 0;
    double physical = 0.0;
    if (!db::decodeSignal(signal, frame, &raw, &physical)) {
      continue;
    }
    if (!text.empty()) {
      text += ", ";
    }
    char value[64];
    std::snprintf(value, sizeof(value), "%g", physical);
    text += signal.name;
    text += '=';
    text += value;
    if (!signal.unit.empty()) {
      text += ' ';
      text += signal.unit;
    }
  }
  return text;
}

}  // namespace nba::trace
