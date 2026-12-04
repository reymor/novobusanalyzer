#ifndef NBA_CORE_INCLUDE_NBA_IO_BLF_WRITER_H_
#define NBA_CORE_INCLUDE_NBA_IO_BLF_WRITER_H_

#include <cstdint>
#include <fstream>
#include <string>

#include "nba/bus/can_frame.h"
#include "nba/io/trace_writer.h"

namespace nba::io {

// Writes classic CAN frames in the Vector Binary Logging (.blf) format.
//
// Objects are buffered and written in zlib-compressed containers, matching
// the layout read by loadBlf and by the MIT-licensed python-can reader, which
// was used as the format reference. CAN FD logging is not implemented yet.
class BlfWriter : public ITraceWriter {
 public:
  BlfWriter() = default;
  ~BlfWriter() override;

  BlfWriter(const BlfWriter&) = delete;
  BlfWriter& operator=(const BlfWriter&) = delete;

  bool start(const std::string& path, std::string* error = nullptr) override;
  bool write(const bus::CanFrame& frame,
             std::string* error = nullptr) override;
  void stop() override;

  bool isOpen() const override { return file_.is_open(); }
  const std::string& lastError() const override { return error_; }
  std::uint64_t frameCount() const override { return frame_count_; }

 private:
  bool writeHeader(std::uint64_t file_size);
  bool flush();
  void setError(const std::string& message);

  std::ofstream file_;
  std::string object_buffer_;
  std::string error_;
  std::uint64_t start_timestamp_ns_ = 0;
  std::uint64_t stop_timestamp_ns_ = 0;
  std::uint64_t uncompressed_size_ = 0;
  std::uint64_t object_count_ = 0;
  std::uint64_t frame_count_ = 0;
  bool has_frames_ = false;
};

}  // namespace nba::io

#endif  // NBA_CORE_INCLUDE_NBA_IO_BLF_WRITER_H_
