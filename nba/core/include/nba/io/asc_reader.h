#ifndef NBA_CORE_INCLUDE_NBA_IO_ASC_READER_H_
#define NBA_CORE_INCLUDE_NBA_IO_ASC_READER_H_

#include <string>
#include <vector>

#include "nba/bus/can_frame.h"

namespace nba::io {

// Read a Vector ASCII (.asc) log into frames.
//
// Classic CAN data and remote frames are supported. Header lines, comments
// and trigger blocks are skipped. Timestamps are converted to nanoseconds and
// channels are kept 1-based, matching the file. Returns false and fills
// `error` with a line-numbered message on failure.
bool loadAsc(const std::string& path, std::vector<bus::CanFrame>& frames,
             std::string* error = nullptr);

}  // namespace nba::io

#endif  // NBA_CORE_INCLUDE_NBA_IO_ASC_READER_H_
