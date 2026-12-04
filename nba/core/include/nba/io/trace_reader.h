#ifndef NBA_CORE_INCLUDE_NBA_IO_TRACE_READER_H_
#define NBA_CORE_INCLUDE_NBA_IO_TRACE_READER_H_

#include <string>
#include <vector>

#include "nba/bus/can_frame.h"

namespace nba::io {

// Load a trace by file extension: .asc (Vector ASCII) or .blf (Vector
// binary). Returns false and fills `error` for unknown extensions or parse
// failures.
bool loadTrace(const std::string& path, std::vector<bus::CanFrame>& frames,
               std::string* error = nullptr);

}  // namespace nba::io

#endif  // NBA_CORE_INCLUDE_NBA_IO_TRACE_READER_H_
