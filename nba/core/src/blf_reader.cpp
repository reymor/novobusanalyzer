#include "nba/io/blf_reader.h"

#include <zlib.h>

#include <cstdint>
#include <cstring>
#include <fstream>
#include <string>
#include <utility>
#include <vector>

namespace nba::io {
namespace {

// Object types from the Vector binary logging format.
constexpr std::uint32_t kCanMessage = 1;
constexpr std::uint32_t kLogContainer = 10;
constexpr std::uint32_t kCanErrorExt = 73;
constexpr std::uint32_t kCanMessage2 = 86;
constexpr std::uint32_t kCanFdMessage = 100;
constexpr std::uint32_t kCanFdMessage64 = 101;

constexpr std::uint16_t kNoCompression = 0;
constexpr std::uint16_t kZlibDeflate = 2;

constexpr std::uint32_t kCanMsgExt = 0x80000000U;
constexpr std::uint8_t kRemoteFlag = 0x80;
constexpr std::uint8_t kDirectionFlag = 0x01;

constexpr std::size_t kBaseHeaderSize = 16;
constexpr std::size_t kFileHeaderStructSize = 72;

std::uint16_t readU16(const char* data) {
  return static_cast<std::uint16_t>(
      static_cast<std::uint8_t>(data[0]) |
      (static_cast<std::uint16_t>(static_cast<std::uint8_t>(data[1])) << 8));
}

std::uint32_t readU32(const char* data) {
  return static_cast<std::uint32_t>(static_cast<std::uint8_t>(data[0])) |
         (static_cast<std::uint32_t>(static_cast<std::uint8_t>(data[1])) << 8) |
         (static_cast<std::uint32_t>(static_cast<std::uint8_t>(data[2])) << 16) |
         (static_cast<std::uint32_t>(static_cast<std::uint8_t>(data[3])) << 24);
}

std::uint64_t readU64(const char* data) {
  return static_cast<std::uint64_t>(readU32(data)) |
         (static_cast<std::uint64_t>(readU32(data + 4)) << 32);
}

// Days since 1970-01-01 for a proleptic Gregorian date. Howard Hinnant's
// algorithm, so no time-zone or platform-specific API is needed.
std::int64_t daysFromCivil(int year, unsigned month, unsigned day) {
  year -= month <= 2 ? 1 : 0;
  const int era = (year >= 0 ? year : year - 399) / 400;
  const unsigned year_of_era = static_cast<unsigned>(year - era * 400);
  const int month_value = static_cast<int>(month) + (month > 2 ? -3 : 9);
  const unsigned month_prime = static_cast<unsigned>(month_value);
  const unsigned day_of_year =
      (153 * month_prime + 2) / 5 + day - 1;
  const unsigned day_of_era =
      year_of_era * 365 + year_of_era / 4 - year_of_era / 100 + day_of_year;
  return static_cast<std::int64_t>(era) * 146097 +
         static_cast<std::int64_t>(day_of_era) - 719468;
}

// Convert the 8-word SYSTEMTIME in the BLF file header to nanoseconds since
// the Unix epoch.
std::uint64_t systemTimeToNanoseconds(const char* data) {
  const int year = readU16(data);
  const unsigned month = readU16(data + 2);
  const unsigned day = readU16(data + 6);
  const unsigned hour = readU16(data + 8);
  const unsigned minute = readU16(data + 10);
  const unsigned second = readU16(data + 12);
  const unsigned millisecond = readU16(data + 14);

  const std::int64_t days = daysFromCivil(year, month, day);
  const std::int64_t seconds = days * 86400 + hour * 3600 + minute * 60 + second;
  return static_cast<std::uint64_t>(seconds) * 1000000000ULL +
         static_cast<std::uint64_t>(millisecond) * 1000000ULL;
}

std::uint8_t dlcToLength(std::uint8_t dlc) {
  static constexpr std::uint8_t kLengths[16] = {
      0, 1, 2, 3, 4, 5, 6, 7, 8, 12, 16, 20, 24, 32, 48, 64};
  return dlc < 16 ? kLengths[dlc] : 64;
}

class BlfReader {
 public:
  BlfReader(std::string path, std::string* error)
      : path_(std::move(path)), error_(error) {}

  bool read(std::vector<bus::CanFrame>& frames);

 private:
  bool readFileHeader();
  void readPayloadObjects(const std::string& data);
  void parseObject(const std::string& data, std::size_t position,
                   std::size_t object_size);
  void parseCanMessage(const char* payload, std::size_t payload_size,
                       std::uint64_t timestamp_ns);
  void parseCanFdMessage(const char* payload, std::size_t payload_size,
                         std::uint64_t timestamp_ns);
  void parseCanErrorExt(const char* payload, std::size_t payload_size,
                        std::uint64_t timestamp_ns);
  void setError(const std::string& message);

  std::string path_;
  std::string* error_ = nullptr;
  std::ifstream file_;
  std::uint64_t start_timestamp_ns_ = 0;
  std::string container_tail_;
  std::vector<bus::CanFrame>* frames_ = nullptr;
};

void BlfReader::setError(const std::string& message) {
  if (error_ != nullptr) {
    *error_ = message;
  }
}

bool BlfReader::readFileHeader() {
  char header[kFileHeaderStructSize] = {};
  if (!file_.read(header, sizeof(header))) {
    setError("truncated BLF file header");
    return false;
  }
  if (std::memcmp(header, "LOGG", 4) != 0) {
    setError("not a BLF file (missing LOGG signature)");
    return false;
  }

  const std::uint32_t header_size = readU32(header + 4);
  if (header_size < kFileHeaderStructSize) {
    setError("invalid BLF header size");
    return false;
  }

  start_timestamp_ns_ = systemTimeToNanoseconds(header + 40);

  if (header_size > kFileHeaderStructSize) {
    file_.seekg(static_cast<std::streamoff>(header_size), std::ios::beg);
    if (!file_) {
      setError("cannot seek past BLF header");
      return false;
    }
  }
  return true;
}

bool BlfReader::read(std::vector<bus::CanFrame>& frames) {
  frames_ = &frames;
  file_.open(path_, std::ios::binary);
  if (!file_.is_open()) {
    setError("cannot open log: " + path_);
    return false;
  }
  if (!readFileHeader()) {
    return false;
  }

  for (;;) {
    char header[kBaseHeaderSize] = {};
    if (!file_.read(header, sizeof(header))) {
      break;  // End of file is a normal stop.
    }
    if (std::memcmp(header, "LOBJ", 4) != 0) {
      setError("missing LOBJ object signature");
      return false;
    }

    const std::uint32_t object_size = readU32(header + 8);
    const std::uint32_t object_type = readU32(header + 12);
    if (object_size < kBaseHeaderSize) {
      setError("invalid BLF object size");
      return false;
    }

    const std::size_t payload_size = object_size - kBaseHeaderSize;
    std::string payload(payload_size, '\0');
    if (payload_size > 0 && !file_.read(payload.data(), payload_size)) {
      setError("truncated BLF object");
      return false;
    }
    const std::size_t padding = object_size % 4;
    if (padding > 0) {
      char discard[4] = {};
      if (!file_.read(discard, padding)) {
        setError("truncated BLF padding");
        return false;
      }
    }

    if (object_type == kLogContainer) {
      if (payload.size() < 16) {
        setError("truncated BLF container");
        return false;
      }
      const std::uint16_t method = readU16(payload.data());
      const std::uint32_t uncompressed_size = readU32(payload.data() + 8);
      const std::string compressed = payload.substr(16);

      std::string data;
      if (method == kNoCompression) {
        data = compressed;
      } else if (method == kZlibDeflate) {
        uLongf output_size = uncompressed_size;
        data.resize(output_size);
        const int result =
            uncompress(reinterpret_cast<Bytef*>(data.data()), &output_size,
                       reinterpret_cast<const Bytef*>(compressed.data()),
                       compressed.size());
        if (result != Z_OK) {
          setError("zlib decompression failed");
          return false;
        }
        data.resize(output_size);
      } else {
        continue;  // Unknown compression, skip the container.
      }
      readPayloadObjects(data);
    }
  }

  return true;
}

void BlfReader::readPayloadObjects(const std::string& data) {
  std::string buffer;
  if (!container_tail_.empty()) {
    buffer = container_tail_ + data;
    container_tail_.clear();
  } else {
    buffer = data;
  }

  std::size_t position = 0;
  while (position + kBaseHeaderSize <= buffer.size()) {
    const std::size_t signature = buffer.find("LOBJ", position);
    if (signature == std::string::npos) {
      break;
    }
    if (signature + kBaseHeaderSize > buffer.size()) {
      container_tail_ = buffer.substr(signature);
      return;
    }

    const char* header = buffer.data() + signature;
    const std::uint32_t object_size = readU32(header + 8);
    if (object_size < kBaseHeaderSize) {
      break;
    }
    if (signature + object_size > buffer.size()) {
      // The object continues in the next container.
      container_tail_ = buffer.substr(signature);
      return;
    }

    parseObject(buffer, signature, object_size);
    position = signature + object_size;
  }

  if (position < buffer.size()) {
    container_tail_ = buffer.substr(position);
  }
}

void BlfReader::parseObject(const std::string& data, std::size_t position,
                            std::size_t object_size) {
  const char* base = data.data() + position;
  const std::uint16_t header_version = readU16(base + 6);
  const std::uint32_t object_type = readU32(base + 12);

  const std::size_t header_size =
      header_version == 1 ? 16 : (header_version == 2 ? 24 : 0);
  if (header_size == 0 || position + kBaseHeaderSize + header_size > data.size()) {
    return;
  }

  const char* object_header = base + kBaseHeaderSize;
  const std::uint32_t flags = readU32(object_header);
  const std::uint64_t raw_timestamp = readU64(object_header + 8);
  const std::uint64_t timestamp_ns =
      start_timestamp_ns_ + raw_timestamp * (flags == 1 ? 10000ULL : 1ULL);

  const char* payload = object_header + header_size;
  const std::size_t payload_size =
      object_size > kBaseHeaderSize + header_size
          ? object_size - kBaseHeaderSize - header_size
          : 0;

  switch (object_type) {
    case kCanMessage:
    case kCanMessage2:
      parseCanMessage(payload, payload_size, timestamp_ns);
      break;
    case kCanFdMessage:
      parseCanFdMessage(payload, payload_size, timestamp_ns);
      break;
    case kCanErrorExt:
      parseCanErrorExt(payload, payload_size, timestamp_ns);
      break;
    default:
      break;
  }
}

void BlfReader::parseCanMessage(const char* payload, std::size_t payload_size,
                                std::uint64_t timestamp_ns) {
  if (payload_size < 16) {
    return;
  }
  const std::uint16_t channel = readU16(payload);
  const std::uint8_t flags = static_cast<std::uint8_t>(payload[2]);
  const std::uint8_t dlc = static_cast<std::uint8_t>(payload[3]);
  const std::uint32_t can_id = readU32(payload + 4);

  bus::CanFrame frame;
  frame.timestamp_ns = timestamp_ns;
  frame.channel = static_cast<std::uint8_t>(channel > 255 ? 255 : channel);
  frame.id = can_id & 0x1FFFFFFFU;
  frame.format = (can_id & kCanMsgExt) != 0 ? bus::CanFormat::Extended
                                           : bus::CanFormat::Standard;
  frame.direction = (flags & kDirectionFlag) != 0 ? bus::CanDirection::Tx
                                                   : bus::CanDirection::Rx;
  frame.remote = (flags & kRemoteFlag) != 0;
  frame.dlc = dlc > 8 ? 8 : dlc;
  if (!frame.remote) {
    std::memcpy(frame.data.data(), payload + 8, frame.dlc);
  }
  frames_->push_back(frame);
}

void BlfReader::parseCanFdMessage(const char* payload, std::size_t payload_size,
                                  std::uint64_t timestamp_ns) {
  if (payload_size < 84) {
    return;
  }
  const std::uint16_t channel = readU16(payload);
  const std::uint8_t flags = static_cast<std::uint8_t>(payload[2]);
  const std::uint8_t dlc_code = static_cast<std::uint8_t>(payload[3]);
  const std::uint32_t can_id = readU32(payload + 4);
  const std::uint8_t fd_flags = static_cast<std::uint8_t>(payload[13]);
  const std::uint8_t valid_bytes = static_cast<std::uint8_t>(payload[14]);

  bus::CanFrame frame;
  frame.timestamp_ns = timestamp_ns;
  frame.channel = static_cast<std::uint8_t>(channel > 255 ? 255 : channel);
  frame.id = can_id & 0x1FFFFFFFU;
  frame.format = (can_id & kCanMsgExt) != 0 ? bus::CanFormat::Extended
                                           : bus::CanFormat::Standard;
  frame.direction = (flags & kDirectionFlag) != 0 ? bus::CanDirection::Tx
                                                   : bus::CanDirection::Rx;
  frame.fd = (fd_flags & 0x01) != 0;
  frame.bitrate_switch = (fd_flags & 0x02) != 0;
  frame.error_state_indicator = (fd_flags & 0x04) != 0;
  frame.remote = (flags & kRemoteFlag) != 0;
  frame.dlc = dlcToLength(dlc_code);
  const std::uint8_t length = valid_bytes < frame.dlc ? valid_bytes : frame.dlc;
  if (!frame.remote && length > 0) {
    std::memcpy(frame.data.data(), payload + 20, length);
  }
  frames_->push_back(frame);
}

void BlfReader::parseCanErrorExt(const char* payload, std::size_t payload_size,
                                 std::uint64_t timestamp_ns) {
  // channel H, length H, flags L, ecc B, position B, dlc B, pad, frame length L,
  // id L, flags ext H, pad, data 8s
  if (payload_size < 32) {
    return;
  }
  const std::uint16_t channel = readU16(payload);
  bus::CanFrame frame;
  frame.timestamp_ns = timestamp_ns;
  frame.error = true;
  frame.channel =
      static_cast<std::uint8_t>(channel > 255 ? 255 : channel);
  frame.dlc = static_cast<std::uint8_t>(payload[10] > 8 ? 8 : payload[10]);
  const std::uint32_t can_id = readU32(payload + 16);
  frame.id = can_id & 0x1FFFFFFFU;
  frame.format = (can_id & kCanMsgExt) != 0 ? bus::CanFormat::Extended
                                           : bus::CanFormat::Standard;
  if (frame.dlc > 0) {
    std::memcpy(frame.data.data(), payload + 24, frame.dlc);
  }
  frames_->push_back(frame);
}

}  // namespace

bool loadBlf(const std::string& path, std::vector<bus::CanFrame>& frames,
             std::string* error) {
  std::vector<bus::CanFrame> result;
  BlfReader reader(path, error);
  if (!reader.read(result)) {
    return false;
  }
  frames = std::move(result);
  return true;
}

}  // namespace nba::io
