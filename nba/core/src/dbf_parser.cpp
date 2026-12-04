#include "nba/db/database.h"

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <locale>
#include <sstream>
#include <utility>

namespace nba::db {
namespace {

std::string trim(const std::string& input) {
  std::size_t begin = 0;
  while (begin < input.size() &&
         std::isspace(static_cast<unsigned char>(input[begin])) != 0) {
    ++begin;
  }
  std::size_t end = input.size();
  while (end > begin &&
         std::isspace(static_cast<unsigned char>(input[end - 1])) != 0) {
    --end;
  }
  return input.substr(begin, end - begin);
}

std::vector<std::string> split(const std::string& input, char delimiter) {
  std::vector<std::string> fields;
  std::string field;
  for (char character : input) {
    if (character == delimiter) {
      fields.push_back(trim(field));
      field.clear();
    } else {
      field.push_back(character);
    }
  }
  fields.push_back(trim(field));
  return fields;
}

bool startsWith(const std::string& text, const std::string& prefix) {
  return text.compare(0, prefix.size(), prefix) == 0;
}

bool parseU64(const std::string& text, std::uint64_t* value) {
  if (text.empty()) {
    return false;
  }
  char* end = nullptr;
  errno = 0;
  const unsigned long long parsed = std::strtoull(text.c_str(), &end, 10);
  if (end == nullptr || *end != '\0' || errno == ERANGE) {
    return false;
  }
  *value = static_cast<std::uint64_t>(parsed);
  return true;
}

bool parseI64(const std::string& text, std::int64_t* value) {
  if (text.empty()) {
    return false;
  }
  char* end = nullptr;
  errno = 0;
  const long long parsed = std::strtoll(text.c_str(), &end, 10);
  if (end == nullptr || *end != '\0' || errno == ERANGE) {
    return false;
  }
  *value = static_cast<std::int64_t>(parsed);
  return true;
}

bool parseDouble(const std::string& text, double* value) {
  std::istringstream stream(text);
  stream.imbue(std::locale::classic());
  double parsed = 0.0;
  stream >> parsed;
  if (stream.fail() || !stream.eof()) {
    return false;
  }
  *value = parsed;
  return true;
}

bool parseMessage(const std::string& text, Message* message,
                  std::string* error) {
  const auto fields = split(text, ',');
  if (fields.size() < 6) {
    *error = "message needs at least 6 fields";
    return false;
  }

  message->name = fields[0];

  std::uint64_t id = 0;
  if (!parseU64(fields[1], &id)) {
    *error = "invalid message id: " + fields[1];
    return false;
  }

  std::uint64_t dlc = 0;
  if (!parseU64(fields[2], &dlc)) {
    *error = "invalid message length: " + fields[2];
    return false;
  }

  const std::string frame_format = fields[5];
  if (frame_format == "X") {
    message->extended = true;
    // BUSMASTER stores extended ids with bit 31 set.
    if (id >= 0x80000000ULL) {
      id -= 0x80000000ULL;
    }
  } else {
    message->extended = false;
  }

  message->id = static_cast<std::uint32_t>(id);
  message->dlc = static_cast<std::uint8_t>(dlc > 64 ? 64 : dlc);
  if (fields.size() >= 7) {
    message->transmitter = fields[6];
  }
  return true;
}

bool signalTypeFromChar(char code, SignalType* type) {
  switch (code) {
    case 'B':
      *type = SignalType::Bool;
      return true;
    case 'I':
      *type = SignalType::Signed;
      return true;
    case 'U':
      *type = SignalType::Unsigned;
      return true;
    case 'F':
      *type = SignalType::Float;
      return true;
    case 'D':
      *type = SignalType::Double;
      return true;
    case 'X':
      *type = SignalType::Int64;
      return true;
    case 'Y':
      *type = SignalType::Uint64;
      return true;
    default:
      return false;
  }
}

bool parseSignal(const std::string& text, const std::string& message_name,
                 Signal* signal, std::string* error) {
  const auto fields = split(text, ',');
  if (fields.size() < 10) {
    *error = "signal in message '" + message_name +
             "' needs at least 10 fields";
    return false;
  }

  signal->name = fields[0];

  std::uint64_t length = 0;
  if (!parseU64(fields[1], &length) || length == 0 || length > 64) {
    *error = "invalid signal length: " + fields[1];
    return false;
  }
  signal->length = static_cast<std::uint16_t>(length);

  std::uint64_t which_byte = 0;
  if (!parseU64(fields[2], &which_byte) || which_byte == 0) {
    *error = "invalid signal byte index: " + fields[2];
    return false;
  }

  std::uint64_t start_bit = 0;
  if (!parseU64(fields[3], &start_bit) || start_bit > 7) {
    *error = "invalid signal start bit: " + fields[3];
    return false;
  }

  if (!signalTypeFromChar(fields[4].empty() ? '\0' : fields[4][0],
                          &signal->type)) {
    *error = "invalid signal type: " + fields[4];
    return false;
  }

  if (!parseU64(fields[5], &signal->maximum)) {
    *error = "invalid signal maximum: " + fields[5];
    return false;
  }
  if (!parseI64(fields[6], &signal->minimum)) {
    *error = "invalid signal minimum: " + fields[6];
    return false;
  }

  if (fields[7] == "1") {
    signal->byte_order = ByteOrder::Intel;
  } else if (fields[7] == "0") {
    signal->byte_order = ByteOrder::Motorola;
  } else {
    *error = "invalid signal byte order: " + fields[7];
    return false;
  }

  if (!parseDouble(fields[8], &signal->offset)) {
    *error = "invalid signal offset: " + fields[8];
    return false;
  }
  if (!parseDouble(fields[9], &signal->scale)) {
    *error = "invalid signal scale: " + fields[9];
    return false;
  }

  if (fields.size() > 10) {
    signal->unit = fields[10];
  }
  if (fields.size() > 11) {
    signal->receiver = fields[11];
  }
  if (fields.size() > 12) {
    signal->multiplex = fields[12];
  }

  signal->start_bit =
      static_cast<std::uint16_t>((which_byte - 1) * 8 + start_bit);
  return true;
}

bool parseValueDescription(const std::string& text,
                           ValueDescription* description, std::string* error) {
  const auto fields = split(text, ',');
  if (fields.size() < 2) {
    *error = "value description needs a text and a value";
    return false;
  }
  description->text = fields[0];
  if (!parseI64(fields[1], &description->value)) {
    *error = "invalid value description value: " + fields[1];
    return false;
  }
  return true;
}

}  // namespace

const Message* Database::findById(std::uint32_t id, bool extended) const {
  for (const auto& message : messages) {
    if (message.id == id && message.extended == extended) {
      return &message;
    }
  }
  return nullptr;
}

bool loadDbf(const std::string& path, Database& out, std::string* error) {
  std::ifstream file(path);
  if (!file.is_open()) {
    if (error != nullptr) {
      *error = "cannot open database: " + path;
    }
    return false;
  }

  Database database;
  Message* current_message = nullptr;
  Signal* current_signal = nullptr;

  std::string line;
  int line_number = 0;
  while (std::getline(file, line)) {
    ++line_number;
    if (!line.empty() && line.back() == '\r') {
      line.pop_back();
    }
    const std::string text = trim(line);
    if (text.empty() || startsWith(text, "//")) {
      continue;
    }

    std::string tag;
    std::string value;
    if (text.front() == '[') {
      const std::size_t close = text.find(']');
      if (close == std::string::npos) {
        continue;
      }
      tag = text.substr(1, close - 1);
      value = trim(text.substr(close + 1));
    } else {
      continue;
    }

    std::string detail;
    if (tag == "DATABASE_VERSION") {
      database.version = value;
    } else if (tag == "PROTOCOL") {
      database.protocol = value;
    } else if (tag == "BUSMASTER_VERSION") {
      database.tool_version = value;
    } else if (tag == "START_MSG") {
      Message message;
      if (!parseMessage(value, &message, &detail)) {
        if (error != nullptr) {
          *error = "line " + std::to_string(line_number) + ": " + detail;
        }
        return false;
      }
      database.messages.push_back(std::move(message));
      current_message = &database.messages.back();
      current_signal = nullptr;
    } else if (tag == "START_SIGNALS") {
      if (current_message == nullptr) {
        if (error != nullptr) {
          *error = "line " + std::to_string(line_number) +
                   ": signal outside of a message";
        }
        return false;
      }
      Signal signal;
      if (!parseSignal(value, current_message->name, &signal, &detail)) {
        if (error != nullptr) {
          *error = "line " + std::to_string(line_number) + ": " + detail;
        }
        return false;
      }
      current_message->signal_list.push_back(std::move(signal));
      current_signal = &current_message->signal_list.back();
    } else if (tag == "VALUE_DESCRIPTION") {
      if (current_signal == nullptr) {
        if (error != nullptr) {
          *error = "line " + std::to_string(line_number) +
                   ": value description outside of a signal";
        }
        return false;
      }
      ValueDescription description;
      if (!parseValueDescription(value, &description, &detail)) {
        if (error != nullptr) {
          *error = "line " + std::to_string(line_number) + ": " + detail;
        }
        return false;
      }
      current_signal->descriptions.push_back(std::move(description));
    } else if (tag == "END_MSG") {
      current_message = nullptr;
      current_signal = nullptr;
    }
  }

  out = std::move(database);
  return true;
}

bool decodeSignal(const Signal& signal, const bus::CanFrame& frame,
                  std::uint64_t* raw, double* physical) {
  if (signal.length == 0 || signal.length > 64) {
    return false;
  }
  if (signal.byte_order != ByteOrder::Intel) {
    // Motorola bit numbering is not implemented yet. Intel covers the
    // BUSMASTER example databases.
    return false;
  }
  if (signal.start_bit + signal.length > frame.length() * 8ULL) {
    return false;
  }

  std::uint64_t value = 0;
  for (std::uint16_t i = 0; i < signal.length; ++i) {
    const std::uint32_t bit = signal.start_bit + i;
    const std::uint32_t byte = bit / 8;
    const std::uint32_t offset = bit % 8;
    if (((frame.data[byte] >> offset) & 0x1U) != 0) {
      value |= (1ULL << i);
    }
  }

  if (signal.isSigned() && signal.length < 64) {
    const std::uint64_t sign_bit = 1ULL << (signal.length - 1);
    if ((value & sign_bit) != 0) {
      value |= ~((1ULL << signal.length) - 1ULL);
    }
  }

  if (raw != nullptr) {
    *raw = value;
  }

  if (physical != nullptr) {
    if (signal.type == SignalType::Float && signal.length == 32) {
      float single = 0.0F;
      const std::uint32_t bits = static_cast<std::uint32_t>(value);
      static_assert(sizeof(single) == sizeof(bits), "unexpected float size");
      std::memcpy(&single, &bits, sizeof(bits));
      *physical = static_cast<double>(single);
    } else if (signal.type == SignalType::Double && signal.length == 64) {
      double wide = 0.0;
      std::memcpy(&wide, &value, sizeof(wide));
      *physical = wide;
    } else {
      const double signed_value =
          signal.isSigned() ? static_cast<double>(static_cast<std::int64_t>(value))
                            : static_cast<double>(value);
      *physical = signed_value * signal.scale + signal.offset;
    }
  }

  return true;
}

}  // namespace nba::db
