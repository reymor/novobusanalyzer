// Verify that a log produced by the application can be read back.

#include <iostream>
#include <string>
#include <vector>

#include "nba/io/trace_reader.h"

int main(int argc, char* argv[]) {
  if (argc < 2) {
    std::cerr << "usage: log_check <file.asc|file.blf>\n";
    return 1;
  }

  std::vector<nba::bus::CanFrame> frames;
  std::string error;
  if (!nba::io::loadTrace(argv[1], frames, &error)) {
    std::cerr << "load failed: " << error << '\n';
    return 2;
  }
  if (frames.empty()) {
    std::cerr << "log contains no frames\n";
    return 3;
  }
  return 0;
}
