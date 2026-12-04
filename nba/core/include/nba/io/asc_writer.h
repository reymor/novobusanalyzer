#ifndef NBA_CORE_INCLUDE_NBA_IO_ASC_WRITER_H_
#define NBA_CORE_INCLUDE_NBA_IO_ASC_WRITER_H_

#include <cstdint>
#include <fstream>
#include <string>

#include "nba/bus/can_frame.h"
#include "nba/io/trace_writer.h"

namespace nba::io {

// Writes classic CAN frames in the Vector ASCII (.asc) format.
//
// The first frame defines the time origin; subsequent timestamps are written
// relative to it, with microsecond resolution. Start() writes the file
// header, stop() closes the trigger block and the file.
class AscWriter : public ITraceWriter {
 public:
  AscWriter() = default;
  ~AscWriter() override;

  AscWriter(const AscWriter&) = delete;
  AscWriter& operator=(const AscWriter&) = delete;

  bool start(const std::string& path, std::string* error = nullptr) override;
  bool write(const bus::CanFrame& frame,
             std::string* error = nullptr) override;
  void stop() override;

  bool isOpen() const override { return file_.is_open(); }
  const std::string& lastError() const override { return error_; }
  std::uint64_t frameCount() const override { return frame_count_; }

 private:
  std::ofstream file_;
  std::string error_;
  std::uint64_t base_timestamp_ns_ = 0;
  bool has_base_ = false;
  std::uint64_t frame_count_ = 0;
};

}  // namespace nba::io

#endif  // NBA_CORE_INCLUDE_NBA_IO_ASC_WRITER_H_
