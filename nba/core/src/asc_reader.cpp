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

// Parse a Vector ASC CAN FD line:
//   <ts> CANFD <ch> <dir> <id> <sym> <brs> <esi> <dlc> <len> <data...>
//   <duration> <length> <flags> <crc> <4 bit-timing fields>
// The symbolic name may be empty and is then collapsed by tokenisation, so the
// data length is located by matching the number of payload tokens.
bool parseFdFrame(const std::vector<std::string>& tokens, bool hex,
                  int line_number, bus::CanFrame* frame,
                  std::string* error) {
  if (tokens.size() < 10) {
    *error = "line " + std::to_string(line_number) + ": incomplete CANFD line";
    return false;
  }

  unsigned long channel = 0;
  if (!parseUnsigned(tokens[2], &channel)) {
    *error = "line " + std::to_string(line_number) +
             ": invalid CANFD channel: " + tokens[2];
    return false;
  }

  const std::string& direction = tokens[3];
  if (direction != "Rx" && direction != "Tx") {
    *error = "line " + std::to_string(line_number) +
             ": invalid CANFD direction: " + direction;
    return false;
  }

  std::string id_text = tokens[4];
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
    *error = "line " + std::to_string(line_number) +
             ": invalid CANFD identifier: " + tokens[4];
    return false;
  }

  // duration, length, flags, crc and four bit-timing fields.
  if (tokens.size() < 8 + 6) {
    *error = "line " + std::to_string(line_number) + ": incomplete CANFD line";
    return false;
  }
  const std::size_t tail_start = tokens.size() - 8;

  std::size_t length_index = 0;
  unsigned long data_length = 0;
  bool found = false;
  for (std::size_t i = 5; i < tail_start; ++i) {
    unsigned long candidate = 0;
    if (!parseUnsigned(tokens[i], &candidate)) {
      continue;
    }
    if (i + 1 + candidate == tail_start) {
      length_index = i;
      data_length = candidate;
      found = true;
      break;
    }
  }
  if (!found || length_index < 8 || data_length > 64) {
    *error = "line " + std::to_string(line_number) +
             ": cannot locate CANFD payload length";
    return false;
  }

  const bool brs = tokens[length_index - 3] == "1";
  const bool esi = tokens[length_index - 2] == "1";

  frame->channel = static_cast<std::uint8_t>(channel > 255 ? 255 : channel);
  frame->id = static_cast<std::uint32_t>(id);
  frame->format = extended ? bus::CanFormat::Extended : bus::CanFormat::Standard;
  frame->direction =
      direction == "Tx" ? bus::CanDirection::Tx : bus::CanDirection::Rx;
  frame->fd = true;
  frame->bitrate_switch = brs;
  frame->error_state_indicator = esi;
  frame->remote = false;
  frame->dlc = static_cast<std::uint8_t>(data_length);

  for (unsigned long i = 0; i < data_length; ++i) {
    if (!parseHexByte(tokens[length_index + 1 + i], &frame->data[i])) {
      *error = "line " + std::to_string(line_number) +
               ": invalid CANFD payload byte";
      return false;
    }
  }
  return true;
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

    if (tokens.size() >= 2 && tokens[1] == "CANFD") {
      bus::CanFrame frame;
      if (!parseFdFrame(tokens, hex, line_number, &frame, error)) {
        return false;
      }
      frame.timestamp_ns = static_cast<std::uint64_t>(seconds * 1e9 + 0.5);
      result.push_back(frame);
      continue;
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
