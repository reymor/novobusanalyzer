#ifndef NBA_CORE_INCLUDE_NBA_IO_BLF_READER_H_
#define NBA_CORE_INCLUDE_NBA_IO_BLF_READER_H_

#include <string>
#include <vector>

#include "nba/bus/can_frame.h"

namespace nba::io {

// Read a Vector Binary Logging (.blf) file into frames.
//
// The reader implements the object and container layout documented by the
// Vector binary logging format and by the MIT-licensed python-can reader,
// which is used here as a behavioural reference. Classic CAN, CAN FD and
// CAN error extension objects are handled; other object types are skipped.
// Timestamps are absolute nanoseconds derived from the file start time.
bool loadBlf(const std::string& path, std::vector<bus::CanFrame>& frames,
             std::string* error = nullptr);

}  // namespace nba::io

#endif  // NBA_CORE_INCLUDE_NBA_IO_BLF_READER_H_
