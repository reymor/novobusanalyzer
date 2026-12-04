#include "nba/io/blf_writer.h"

#include <zlib.h>

#include <cstring>

namespace nba::io {
namespace {

constexpr std::uint64_t kFileHeaderSize = 144;
constexpr std::size_t kBaseHeaderSize = 16;
constexpr std::size_t kObjectHeaderV1Size = 16;
constexpr std::size_t kCanMessageSize = 16;
constexpr std::size_t kCanFdMessageSize = 84;
constexpr std::size_t kLogContainerHeaderSize = 16;
constexpr std::size_t kMaximumContainerSize = 128 * 1024;

constexpr std::uint32_t kCanMessage = 1;
constexpr std::uint32_t kCanFdMessage = 100;
constexpr std::uint32_t kLogContainer = 10;
constexpr std::uint16_t kTimeOneNanos = 2;
constexpr std::uint16_t kZlibDeflate = 2;
constexpr std::uint32_t kCanMsgExt = 0x80000000U;
constexpr std::uint8_t kRemoteFlag = 0x80;
constexpr std::uint8_t kDirectionFlag = 0x01;

void putU16(std::string& out, std::uint16_t value) {
  out.push_back(static_cast<char>(value & 0xFF));
  out.push_back(static_cast<char>((value >> 8) & 0xFF));
}

void putU32(std::string& out, std::uint32_t value) {
  for (int shift = 0; shift < 32; shift += 8) {
    out.push_back(static_cast<char>((value >> shift) & 0xFF));
  }
}

void putU64(std::string& out, std::uint64_t value) {
  for (int shift = 0; shift < 64; shift += 8) {
    out.push_back(static_cast<char>((value >> shift) & 0xFF));
  }
}

std::uint8_t lengthToDlc(std::uint8_t length) {
  if (length <= 8) {
    return length;
  }
  if (length <= 12) {
    return 9;
  }
  if (length <= 16) {
    return 10;
  }
  if (length <= 20) {
    return 11;
  }
  if (length <= 24) {
    return 12;
  }
  if (length <= 32) {
    return 13;
  }
  if (length <= 48) {
    return 14;
  }
  return 15;
}

// Inverse of Howard Hinnant's days-from-civil algorithm.
void civilFromDays(std::int64_t days, int* year, unsigned* month,
                   unsigned* day) {
  days += 719468;
  const std::int64_t era = (days >= 0 ? days : days - 146096) / 146097;
  const unsigned day_of_era =
      static_cast<unsigned>(days - era * 146097);
  const unsigned year_of_era =
      (day_of_era - day_of_era / 1460 + day_of_era / 36524 -
       day_of_era / 146096) /
      365;
  const int y = static_cast<int>(year_of_era) + static_cast<int>(era) * 400;
  const unsigned day_of_year =
      day_of_era - (365 * year_of_era + year_of_era / 4 - year_of_era / 100);
  const unsigned month_prime = (5 * day_of_year + 2) / 153;
  *day = day_of_year - (153 * month_prime + 2) / 5 + 1;
  *month = static_cast<unsigned>(
      static_cast<int>(month_prime) + (month_prime < 10 ? 3 : -9));
  *year = y + (*month <= 2 ? 1 : 0);
}

void systemTimeFromNanoseconds(std::uint64_t nanoseconds,
                               std::uint16_t words[8]) {
  const std::uint64_t seconds = nanoseconds / 1000000000ULL;
  const std::uint16_t milliseconds =
      static_cast<std::uint16_t>((nanoseconds % 1000000000ULL) / 1000000ULL);

  const std::int64_t days = static_cast<std::int64_t>(seconds / 86400ULL);
  const std::uint64_t remainder = seconds % 86400ULL;

  int year = 1970;
  unsigned month = 1;
  unsigned day = 1;
  civilFromDays(days, &year, &month, &day);

  words[0] = static_cast<std::uint16_t>(year);
  words[1] = static_cast<std::uint16_t>(month);
  words[2] = 0;  // day of week, unused by the reader
  words[3] = static_cast<std::uint16_t>(day);
  words[4] = static_cast<std::uint16_t>(remainder / 3600ULL);
  words[5] = static_cast<std::uint16_t>((remainder % 3600ULL) / 60ULL);
  words[6] = static_cast<std::uint16_t>(remainder % 60ULL);
  words[7] = milliseconds;
}

}  // namespace

BlfWriter::~BlfWriter() { stop(); }

void BlfWriter::setError(const std::string& message) { error_ = message; }

bool BlfWriter::writeHeader(std::uint64_t file_size) {
  std::string header;
  header.reserve(kFileHeaderSize);
  header += "LOGG";
  putU32(header, static_cast<std::uint32_t>(kFileHeaderSize));
  // application id, application version, binary format version
  header.push_back(5);
  header.push_back(0);
  header.push_back(0);
  header.push_back(0);
  header.push_back(2);
  header.push_back(6);
  header.push_back(8);
  header.push_back(1);
  putU64(header, file_size);
  putU64(header, uncompressed_size_);
  putU32(header, static_cast<std::uint32_t>(object_count_));
  putU32(header, 0);

  std::uint16_t start[8] = {};
  std::uint16_t stop[8] = {};
  if (has_frames_) {
    systemTimeFromNanoseconds(start_timestamp_ns_, start);
    systemTimeFromNanoseconds(stop_timestamp_ns_, stop);
  }
  for (int i = 0; i < 8; ++i) {
    putU16(header, start[i]);
  }
  for (int i = 0; i < 8; ++i) {
    putU16(header, stop[i]);
  }
  while (header.size() < kFileHeaderSize) {
    header.push_back('\0');
  }

  file_.write(header.data(), static_cast<std::streamsize>(header.size()));
  return file_.good();
}

bool BlfWriter::start(const std::string& path, std::string* error) {
  stop();
  file_.open(path, std::ios::out | std::ios::binary | std::ios::trunc);
  if (!file_.is_open()) {
    setError("cannot open BLF for writing: " + path);
    if (error != nullptr) {
      *error = error_;
    }
    return false;
  }

  start_timestamp_ns_ = 0;
  stop_timestamp_ns_ = 0;
  uncompressed_size_ = kFileHeaderSize;
  object_count_ = 0;
  frame_count_ = 0;
  has_frames_ = false;
  object_buffer_.clear();
  error_.clear();

  if (!writeHeader(kFileHeaderSize)) {
    setError("cannot write BLF header");
    if (error != nullptr) {
      *error = error_;
    }
    return false;
  }
  return true;
}

bool BlfWriter::write(const bus::CanFrame& frame, std::string* error) {
  if (!file_.is_open()) {
    setError("log is not open");
    if (error != nullptr) {
      *error = error_;
    }
    return false;
  }

  if (!has_frames_) {
    start_timestamp_ns_ = frame.timestamp_ns;
    has_frames_ = true;
  }
  stop_timestamp_ns_ = frame.timestamp_ns > stop_timestamp_ns_
                           ? frame.timestamp_ns
                           : stop_timestamp_ns_;
  const std::uint64_t relative =
      frame.timestamp_ns >= start_timestamp_ns_
          ? frame.timestamp_ns - start_timestamp_ns_
          : 0;

  const std::uint32_t object_type = frame.fd ? kCanFdMessage : kCanMessage;
  const std::uint32_t payload_size = static_cast<std::uint32_t>(
      frame.fd ? kCanFdMessageSize : kCanMessageSize);
  const std::uint32_t object_size = static_cast<std::uint32_t>(
      kBaseHeaderSize + kObjectHeaderV1Size + payload_size);

  std::string object;
  object.reserve(object_size);
  object += "LOBJ";
  putU16(object, static_cast<std::uint16_t>(kBaseHeaderSize +
                                            kObjectHeaderV1Size));
  putU16(object, 1);  // object header version
  putU32(object, object_size);
  putU32(object, object_type);

  putU32(object, kTimeOneNanos);
  putU16(object, 0);  // client index
  putU16(object, 0);  // object version
  putU64(object, relative);

  putU16(object, frame.channel);
  std::uint8_t flags = 0;
  if (frame.remote) {
    flags |= kRemoteFlag;
  }
  if (frame.direction == bus::CanDirection::Tx) {
    flags |= kDirectionFlag;
  }
  object.push_back(static_cast<char>(flags));

  const std::uint32_t can_id =
      frame.id | (frame.isExtended() ? kCanMsgExt : 0U);
  if (frame.fd) {
    object.push_back(static_cast<char>(lengthToDlc(frame.length())));
    putU32(object, can_id);
    putU32(object, 0);  // frame length in bits, unused
    object.push_back(0);  // bit count, unused
    std::uint8_t fd_flags = 0x01;  // EDL
    if (frame.bitrate_switch) {
      fd_flags |= 0x02;
    }
    if (frame.error_state_indicator) {
      fd_flags |= 0x04;
    }
    object.push_back(static_cast<char>(fd_flags));
    object.push_back(static_cast<char>(frame.length()));
    for (int i = 0; i < 5; ++i) {
      object.push_back('\0');
    }
    for (std::size_t i = 0; i < 64; ++i) {
      object.push_back(
          static_cast<char>(i < frame.length() ? frame.data[i] : 0));
    }
  } else {
    object.push_back(static_cast<char>(frame.length()));
    putU32(object, can_id);
    for (std::size_t i = 0; i < 8; ++i) {
      object.push_back(
          static_cast<char>(i < frame.length() ? frame.data[i] : 0));
    }
  }

  object_buffer_ += object;
  ++object_count_;
  ++frame_count_;

  if (object_buffer_.size() >= kMaximumContainerSize) {
    if (!flush()) {
      if (error != nullptr) {
        *error = error_;
      }
      return false;
    }
  }
  return true;
}

bool BlfWriter::flush() {
  if (object_buffer_.empty()) {
    return true;
  }

  uLongf compressed_size = compressBound(object_buffer_.size());
  std::string compressed(compressed_size, '\0');
  const int result =
      compress2(reinterpret_cast<Bytef*>(compressed.data()), &compressed_size,
                reinterpret_cast<const Bytef*>(object_buffer_.data()),
                object_buffer_.size(), 6);
  if (result != Z_OK) {
    setError("zlib compression failed");
    return false;
  }
  compressed.resize(compressed_size);

  const std::uint32_t object_size = static_cast<std::uint32_t>(
      kBaseHeaderSize + kLogContainerHeaderSize + compressed.size());
  std::string container;
  container.reserve(object_size + 3);
  container += "LOBJ";
  putU16(container, static_cast<std::uint16_t>(kBaseHeaderSize));
  putU16(container, 1);
  putU32(container, object_size);
  putU32(container, kLogContainer);

  putU16(container, kZlibDeflate);
  for (int i = 0; i < 6; ++i) {
    container.push_back('\0');
  }
  putU32(container, static_cast<std::uint32_t>(object_buffer_.size()));
  for (int i = 0; i < 4; ++i) {
    container.push_back('\0');
  }
  container += compressed;
  // Vector/python-can pad containers by (object_size % 4) bytes, not to the
  // next 4-byte boundary.
  for (std::size_t i = 0; i < (object_size % 4); ++i) {
    container.push_back('\0');
  }

  file_.write(container.data(),
              static_cast<std::streamsize>(container.size()));
  if (!file_.good()) {
    setError("BLF write failed");
    return false;
  }

  uncompressed_size_ += kBaseHeaderSize + kLogContainerHeaderSize +
                        object_buffer_.size();
  object_buffer_.clear();
  return true;
}

void BlfWriter::stop() {
  if (!file_.is_open()) {
    return;
  }
  flush();

  const std::uint64_t file_size =
      static_cast<std::uint64_t>(file_.tellp());
  file_.seekp(0);
  writeHeader(file_size);
  file_.flush();
  file_.close();
}

}  // namespace nba::io
