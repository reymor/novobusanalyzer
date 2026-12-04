#include "nba/io/asc_reader.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <locale>
#include <sstream>
#include <vector>

namespace nba::io {
namespace {

std::vector<std::string> tokenize(const std::string& line) {
  std::vector<std::string> tokens;
  std::istringstream stream(line);
  std::string token;
  while (stream >> token) {
    tokens.push_back(token);
  }
  return tokens;
}

bool parseDouble(const std::string& text, double* value) {
  std::istringstream stream(text);
  stream.imbue(std::locale::classic());
  double parsed = 0.0;
  stream >> parsed;
  if (stream.fail()) {
    return false;
  }
  *value = parsed;
  return true;
}

bool parseUnsigned(const std::string& text, unsigned long* value) {
  char* end = nullptr;
  const unsigned long parsed = std::strtoul(text.c_str(), &end, 10);
  if (end == nullptr || *end != '\0') {
    return false;
  }
  *value = parsed;
  return true;
}

bool parseHexByte(const std::string& text, std::uint8_t* value) {
  if (text.empty() || text.size() > 2) {
    return false;
  }
  char* end = nullptr;
  const unsigned long parsed = std::strtoul(text.c_str(), &end, 16);
  if (end == nullptr || *end != '\0' || parsed > 0xFF) {
    return false;
  }
  *value = static_cast<std::uint8_t>(parsed);
  return true;
}

std::string lowercase(std::string text) {
  std::transform(text.begin(), text.end(), text.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return text;
}

}  // namespace

bool loadAsc(const std::string& path, std::vector<bus::CanFrame>& frames,
             std::string* error) {
  std::ifstream file(path);
  if (!file.is_open()) {
    if (error != nullptr) {
      *error = "cannot open log: " + path;
    }
    return false;
  }

  std::vector<bus::CanFrame> result;
  bool hex = true;
  std::string line;
  int line_number = 0;

  while (std::getline(file, line)) {
    ++line_number;
    if (!line.empty() && line.back() == '\r') {
      line.pop_back();
    }

    const std::string lowered = lowercase(line);
    if (lowered.find("base dec") != std::string::npos) {
      hex = false;
      continue;
    }
    if (lowered.find("base hex") != std::string::npos) {
      hex = true;
      continue;
    }

    const auto tokens = tokenize(line);
    if (tokens.empty()) {
      continue;
    }
    // A frame line starts with the timestamp. Everything else is a header,
    // comment or trigger marker and is skipped.
    if (!std::isdigit(static_cast<unsigned char>(tokens[0][0]))) {
      continue;
    }

    if (tokens.size() < 6) {
      // Header lines such as "0.000000 Start of measurement" start with a
      // number but are not frames.
      continue;
    }

    double seconds = 0.0;
    if (!parseDouble(tokens[0], &seconds)) {
      if (error != nullptr) {
        *error = "line " + std::to_string(line_number) +
                 ": invalid timestamp: " + tokens[0];
      }
      return false;
    }

    unsigned long channel = 0;
    if (!parseUnsigned(tokens[1], &channel)) {
      if (error != nullptr) {
        *error = "line " + std::to_string(line_number) +
                 ": invalid channel: " + tokens[1];
      }
      return false;
    }

    std::string id_text = tokens[2];
    bool extended = false;
    if (!id_text.empty() &&
        (id_text.back() == 'x' || id_text.back() == 'X')) {
      extended = true;
      id_text.pop_back();
    }

    char* id_end = nullptr;
    const unsigned long id =
        std::strtoul(id_text.c_str(), &id_end, hex ? 16 : 10);
    if (id_end == nullptr || *id_end != '\0' || id > 0x1FFFFFFFUL) {
      if (error != nullptr) {
        *error = "line " + std::to_string(line_number) +
                 ": invalid identifier: " + tokens[2];
      }
      return false;
    }

    const std::string& direction = tokens[3];
    if (direction != "Rx" && direction != "Tx") {
      if (error != nullptr) {
        *error = "line " + std::to_string(line_number) +
                 ": invalid direction: " + direction;
      }
      return false;
    }

    const std::string& type = tokens[4];
    if (type != "d" && type != "r") {
      if (error != nullptr) {
        *error = "line " + std::to_string(line_number) +
                 ": unsupported frame type: " + type;
      }
      return false;
    }

    unsigned long dlc = 0;
    if (!parseUnsigned(tokens[5], &dlc) || dlc > 64) {
      if (error != nullptr) {
        *error = "line " + std::to_string(line_number) +
                 ": invalid data length: " + tokens[5];
      }
      return false;
    }

    bus::CanFrame frame;
    frame.timestamp_ns = static_cast<std::uint64_t>(seconds * 1e9 + 0.5);
    frame.channel = static_cast<std::uint8_t>(channel > 255 ? 255 : channel);
    frame.id = static_cast<std::uint32_t>(id);
    frame.format = extended ? bus::CanFormat::Extended : bus::CanFormat::Standard;
    frame.direction =
        direction == "Tx" ? bus::CanDirection::Tx : bus::CanDirection::Rx;
    frame.remote = type == "r";
    frame.dlc = static_cast<std::uint8_t>(dlc);

    if (!frame.remote) {
      if (tokens.size() < 6 + dlc) {
        if (error != nullptr) {
          *error = "line " + std::to_string(line_number) +
                   ": missing payload bytes";
        }
        return false;
      }
      for (unsigned long i = 0; i < dlc; ++i) {
        if (!parseHexByte(tokens[6 + i], &frame.data[i])) {
          if (error != nullptr) {
            *error = "line " + std::to_string(line_number) +
                     ": invalid payload byte: " + tokens[6 + i];
          }
          return false;
        }
      }
    }

    result.push_back(frame);
  }

  frames = std::move(result);
  return true;
}

}  // namespace nba::io
