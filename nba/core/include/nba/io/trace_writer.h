#ifndef NBA_CORE_INCLUDE_NBA_IO_TRACE_WRITER_H_
#define NBA_CORE_INCLUDE_NBA_IO_TRACE_WRITER_H_

#include <cstdint>
#include <memory>
#include <string>

#include "nba/bus/can_frame.h"

namespace nba::io {

// Common interface for trace writers.
class ITraceWriter {
 public:
  virtual ~ITraceWriter() = default;

  virtual bool start(const std::string& path, std::string* error = nullptr) = 0;
  virtual bool write(const bus::CanFrame& frame,
                     std::string* error = nullptr) = 0;
  virtual void stop() = 0;

  virtual bool isOpen() const = 0;
  virtual std::uint64_t frameCount() const = 0;
  virtual const std::string& lastError() const = 0;
};

// Create a writer for the path extension: .blf selects BlfWriter, anything
// else selects AscWriter.
std::unique_ptr<ITraceWriter> createTraceWriter(const std::string& path);

}  // namespace nba::io

#endif  // NBA_CORE_INCLUDE_NBA_IO_TRACE_WRITER_H_
