#include "nba/io/trace_reader.h"

#include <algorithm>
#include <cctype>

#include "nba/io/asc_reader.h"
#include "nba/io/blf_reader.h"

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

bool loadTrace(const std::string& path, std::vector<bus::CanFrame>& frames,
               std::string* error) {
  const std::string extension = lowercaseExtension(path);
  if (extension == ".asc") {
    return loadAsc(path, frames, error);
  }
  if (extension == ".blf") {
    return loadBlf(path, frames, error);
  }
  if (error != nullptr) {
    *error = "unsupported trace format'" + extension +
             "' (expected .asc or .blf)";
  }
  return false;
}

}  // namespace nba::io
