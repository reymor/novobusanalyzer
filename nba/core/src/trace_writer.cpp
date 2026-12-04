#include "nba/io/trace_writer.h"

#include <algorithm>
#include <cctype>
#include <memory>

#include "nba/io/asc_writer.h"
#include "nba/io/blf_writer.h"

namespace nba::io {
namespace {

std::string lowercaseExtension(const std::string& path) {
  const std::size_t dot = path.find_last_of('.');
  if (dot == std::string::npos) {
    return {};
  }
  std::string extension = path.substr(dot);
  std::transform(extension.begin(), extension.end(), extension.begin(),
                 [](unsigned char c) {
                   return static_cast<char>(std::tolower(c));
                 });
  return extension;
}

}  // namespace

std::unique_ptr<ITraceWriter> createTraceWriter(const std::string& path) {
  if (lowercaseExtension(path) == ".blf") {
    return std::make_unique<BlfWriter>();
  }
  return std::make_unique<AscWriter>();
}

}  // namespace nba::io
