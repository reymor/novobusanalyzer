#include "nba/io/asc_writer.h"

#include <ctime>
#include <iomanip>
#include <locale>
#include <sstream>

namespace nba::io {
namespace {

void setError(std::string* destination, const std::string& message) {
  if (destination != nullptr) {
    *destination = message;
  }
}

}  // namespace

AscWriter::~AscWriter() { stop(); }

bool AscWriter::start(const std::string& path, std::string* error) {
  stop();
  file_.open(path, std::ios::out | std::ios::trunc);
  if (!file_.is_open()) {
    error_ = "cannot open log for writing: " + path;
    setError(error, error_);
    return false;
  }

  std::time_t now = std::time(nullptr);
  std::tm local {};
#if defined(_WIN32)
  localtime_s(&local, &now);
#else
  localtime_r(&now, &local);
#endif
  char date[64] = {};
  std::strftime(date, sizeof(date), "%a %b %d %I:%M:%S %p %Y", &local);

  file_ << "date " << date << "\n";
  file_ << "base hex  timestamps relative\n";
  file_ << "internal events logged\n";
  file_ << "// version 8.0.0 (NovoBusAnalyzer)\n";
  file_ << "Begin Triggerblock\n";

  base_timestamp_ns_ = 0;
  has_base_ = false;
  frame_count_ = 0;
  error_.clear();
  return true;
}

bool AscWriter::write(const bus::CanFrame& frame, std::string* error) {
  if (!file_.is_open()) {
    error_ = "log is not open";
    setError(error, error_);
    return false;
  }
  if (frame.fd) {
    error_ = "CAN FD logging is not implemented";
    setError(error, error_);
    return false;
  }

  if (!has_base_) {
    base_timestamp_ns_ = frame.timestamp_ns;
    has_base_ = true;
  }
  const std::uint64_t offset_ns =
      frame.timestamp_ns > base_timestamp_ns_
          ? frame.timestamp_ns - base_timestamp_ns_
          : 0;
  const double seconds = static_cast<double>(offset_ns) / 1000000000.0;

  std::ostringstream line;
  line.imbue(std::locale::classic());
  line << ' ' << std::fixed << std::setprecision(6) << seconds << ' '
       << static_cast<unsigned>(frame.channel) << "  ";

  std::ostringstream identifier;
  identifier << std::uppercase << std::hex << frame.id;
  std::string id_text = identifier.str();
  if (frame.isExtended()) {
    id_text += 'x';
  }
  line << std::left << std::setw(16) << id_text << ' '
       << (frame.direction == bus::CanDirection::Tx ? "Tx" : "Rx") << "   "
       << (frame.remote ? 'r' : 'd') << ' '
       << static_cast<unsigned>(frame.length());

  if (!frame.remote) {
    line << std::right;
    for (std::uint8_t i = 0; i < frame.length(); ++i) {
      line << ' ' << std::uppercase << std::hex << std::setw(2)
           << std::setfill('0') << static_cast<unsigned>(frame.data[i]);
    }
  }
  line << '\n';

  file_ << line.str();
  if (!file_.good()) {
    error_ = "write failed";
    setError(error, error_);
    return false;
  }
  ++frame_count_;
  return true;
}

void AscWriter::stop() {
  if (file_.is_open()) {
    file_ << "End TriggerBlock\n";
    file_.flush();
    file_.close();
  }
}

}  // namespace nba::io
