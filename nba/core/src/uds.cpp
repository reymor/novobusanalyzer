#include "nba/uds/uds.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>

namespace nba::uds {
namespace {

constexpr std::uint8_t kNrcGeneralReject = 0x10;
constexpr std::uint8_t kNrcServiceNotSupported = 0x11;
constexpr std::uint8_t kNrcSubFunctionNotSupported = 0x12;
constexpr std::uint8_t kNrcIncorrectLength = 0x13;
constexpr std::uint8_t kNrcBusyRepeat = 0x21;
constexpr std::uint8_t kNrcConditionsNotCorrect = 0x22;
constexpr std::uint8_t kNrcRequestSequenceError = 0x24;
constexpr std::uint8_t kNrcRequestOutOfRange = 0x31;
constexpr std::uint8_t kNrcSecurityDenied = 0x33;
constexpr std::uint8_t kNrcInvalidKey = 0x35;
constexpr std::uint8_t kNrcTooManyAttempts = 0x36;
constexpr std::uint8_t kNrcDelayNotExpired = 0x37;
constexpr std::uint8_t kNrcResponsePending = 0x78;

}  // namespace

const char* nrcText(std::uint8_t nrc) {
  switch (nrc) {
    case kNrcGeneralReject:
      return "General reject";
    case kNrcServiceNotSupported:
      return "Service not supported";
    case kNrcSubFunctionNotSupported:
      return "Sub-function not supported";
    case kNrcIncorrectLength:
      return "Incorrect message length or invalid format";
    case kNrcBusyRepeat:
      return "Busy, repeat request";
    case kNrcConditionsNotCorrect:
      return "Conditions not correct";
    case kNrcRequestSequenceError:
      return "Request sequence error";
    case kNrcRequestOutOfRange:
      return "Request out of range";
    case kNrcSecurityDenied:
      return "Security access denied";
    case kNrcInvalidKey:
      return "Invalid key";
    case kNrcTooManyAttempts:
      return "Exceeded number of attempts";
    case kNrcDelayNotExpired:
      return "Required time delay not expired";
    case kNrcResponsePending:
      return "Response pending";
    default:
      return "Unknown negative response";
  }
}

const char* serviceName(std::uint8_t sid) {
  switch (sid) {
    case 0x10:
      return "Diagnostic Session Control";
    case 0x11:
      return "ECU Reset";
    case 0x14:
      return "Clear Diagnostic Information";
    case 0x19:
      return "Read DTC Information";
    case 0x22:
      return "Read Data By Identifier";
    case 0x23:
      return "Read Memory By Address";
    case 0x27:
      return "Security Access";
    case 0x28:
      return "Communication Control";
    case 0x2E:
      return "Write Data By Identifier";
    case 0x2F:
      return "Input Output Control";
    case 0x31:
      return "Routine Control";
    case 0x3E:
      return "Tester Present";
    case 0x85:
      return "Control DTC Setting";
    case 0x7F:
      return "Negative Response";
    default:
      return "Service";
  }
}

std::string bytesToHex(const std::vector<std::uint8_t>& bytes,
                       bool with_prefix) {
  std::string text;
  char byte[8];
  for (std::size_t i = 0; i < bytes.size(); ++i) {
    if (i != 0) {
      text.push_back(' ');
    }
    std::snprintf(byte, sizeof(byte), with_prefix ? "0x%02X" : "%02X",
                  bytes[i]);
    text += byte;
  }
  return text;
}

bool parseHex(const std::string& text, std::vector<std::uint8_t>& bytes) {
  bytes.clear();
  std::string token;
  auto flush = [&]() {
    if (token.empty()) {
      return true;
    }
    if (token.size() > 2 && token[0] == '0' &&
        (token[1] == 'x' || token[1] == 'X')) {
      token.erase(0, 2);
    }
    if (token.empty() || (token.size() % 2) != 0) {
      return false;
    }
    for (std::size_t i = 0; i < token.size(); i += 2) {
      const std::string pair = token.substr(i, 2);
      char* end = nullptr;
      const unsigned long value = std::strtoul(pair.c_str(), &end, 16);
      if (end == nullptr || *end != '\0' || value > 0xFF) {
        return false;
      }
      bytes.push_back(static_cast<std::uint8_t>(value));
    }
    token.clear();
    return true;
  };

  for (char character : text) {
    if (std::isspace(static_cast<unsigned char>(character)) != 0 ||
        character == ',' || character == ';') {
      if (!flush()) {
        return false;
      }
    } else {
      token.push_back(character);
    }
  }
  return flush();
}

IsoTp::IsoTp(Config config) : config_(config) {}

void IsoTp::setConfig(const Config& config) { config_ = config; }
void IsoTp::setSender(FrameSender sender) { sender_ = std::move(sender); }
void IsoTp::setPduHandler(PduHandler handler) {
  handler_ = std::move(handler);
}

bool IsoTp::sendFrame(const std::array<std::uint8_t, 8>& data) {
  if (!sender_) {
    error_ = "no CAN sender";
    return false;
  }
  nba::bus::CanFrame frame;
  frame.id = config_.request_id;
  frame.format = config_.extended_id ? nba::bus::CanFormat::Extended
                                     : nba::bus::CanFormat::Standard;
  frame.channel = config_.channel;
  frame.dlc = 8;
  std::copy(data.begin(), data.end(), frame.data.begin());
  frame.direction = nba::bus::CanDirection::Tx;
  if (!sender_(frame)) {
    error_ = "CAN send failed";
    return false;
  }
  return true;
}

bool IsoTp::send(const std::vector<std::uint8_t>& pdu,
                 std::uint64_t now_ms) {
  if (tx_active_ || rx_active_) {
    error_ = "transport busy";
    return false;
  }
  if (pdu.empty() || pdu.size() > 4095) {
    error_ = "invalid PDU length";
    return false;
  }
  error_.clear();

  if (pdu.size() <= 7) {
    std::array<std::uint8_t, 8> data {};
    data.fill(config_.padding_byte);
    data[0] = static_cast<std::uint8_t>(pdu.size());
    std::copy(pdu.begin(), pdu.end(), data.begin() + 1);
    return sendFrame(data);
  }

  tx_pdu_ = pdu;
  tx_offset_ = 6;
  tx_sequence_ = 1;
  tx_active_ = true;
  tx_block_size_ = 0;
  tx_block_remaining_ = 0;
  tx_waiting_fc_ = config_.wait_for_flow_control;
  tx_next_ms_ = now_ms;

  std::array<std::uint8_t, 8> first {};
  first.fill(config_.padding_byte);
  first[0] = static_cast<std::uint8_t>(0x10 | ((pdu.size() >> 8) & 0x0F));
  first[1] = static_cast<std::uint8_t>(pdu.size() & 0xFF);
  std::copy(pdu.begin(), pdu.begin() + 6, first.begin() + 2);
  if (!sendFrame(first)) {
    tx_active_ = false;
    return false;
  }
  return true;
}

void IsoTp::onFrame(const nba::bus::CanFrame& frame,
                    std::uint64_t now_ms) {
  if (frame.id != config_.response_id ||
      frame.isExtended() != config_.extended_id) {
    return;
  }
  const std::size_t length = frame.length();
  if (length == 0) {
    return;
  }

  const std::uint8_t pci = frame.data[0];
  const std::uint8_t type = pci & 0xF0;

  if (type == 0x00) {  // Single frame.
    const std::size_t size = std::min<std::size_t>(pci & 0x0F, length - 1);
    std::vector<std::uint8_t> pdu(frame.data.begin() + 1,
                                  frame.data.begin() + 1 + size);
    if (handler_) {
      handler_(pdu);
    }
    return;
  }

  if (type == 0x10) {  // First frame.
    if (length < 2) {
      return;
    }
    rx_expected_ =
        (static_cast<std::size_t>(pci & 0x0F) << 8) | frame.data[1];
    rx_pdu_.assign(frame.data.begin() + 2,
                   frame.data.begin() + std::min<std::size_t>(length, 8));
    rx_sequence_ = 1;
    rx_active_ = true;

    std::array<std::uint8_t, 8> fc {};
    fc.fill(config_.padding_byte);
    fc[0] = 0x30;
    fc[1] = config_.block_size;
    fc[2] = config_.st_min_ms;
    sendFrame(fc);

    if (rx_pdu_.size() >= rx_expected_) {
      finishReceive();
    }
    return;
  }

  if (type == 0x20) {  // Consecutive frame.
    if (!rx_active_) {
      return;
    }
    const std::uint8_t sequence = pci & 0x0F;
    if (sequence != rx_sequence_) {
      rx_active_ = false;
      error_ = "consecutive frame sequence error";
      return;
    }
    for (std::size_t i = 1; i < length && rx_pdu_.size() < rx_expected_; ++i) {
      rx_pdu_.push_back(frame.data[i]);
    }
    rx_sequence_ = static_cast<std::uint8_t>((rx_sequence_ + 1) & 0x0F);
    if (rx_pdu_.size() >= rx_expected_) {
      finishReceive();
    }
    return;
  }

  if (type == 0x30) {  // Flow control.
    if (!tx_active_ || !tx_waiting_fc_ || length < 3) {
      return;
    }
    const std::uint8_t flow = pci & 0x0F;
    if (flow == 0) {  // Continue to send.
      tx_block_size_ = frame.data[1];
      tx_block_remaining_ = tx_block_size_;
      tx_waiting_fc_ = false;
      tx_next_ms_ = now_ms;
    } else if (flow == 1) {  // Wait.
      tx_next_ms_ = now_ms + config_.p2_ms;
    } else {  // Overflow.
      tx_active_ = false;
      error_ = "flow control overflow";
    }
  }
}

void IsoTp::tick(std::uint64_t now_ms) {
  if (!tx_active_ || tx_waiting_fc_ || now_ms < tx_next_ms_) {
    return;
  }

  for (;;) {
    if (tx_offset_ >= tx_pdu_.size()) {
      tx_active_ = false;
      break;
    }

    std::array<std::uint8_t, 8> data {};
    data.fill(config_.padding_byte);
    data[0] = static_cast<std::uint8_t>(0x20 | tx_sequence_);
    const std::size_t count =
        std::min<std::size_t>(7, tx_pdu_.size() - tx_offset_);
    std::copy(tx_pdu_.begin() + static_cast<std::ptrdiff_t>(tx_offset_),
              tx_pdu_.begin() + static_cast<std::ptrdiff_t>(tx_offset_ + count),
              data.begin() + 1);
    if (!sendFrame(data)) {
      tx_active_ = false;
      break;
    }
    tx_offset_ += count;
    tx_sequence_ = static_cast<std::uint8_t>((tx_sequence_ + 1) & 0x0F);

    if (config_.st_min_ms > 0) {
      tx_next_ms_ = now_ms + config_.st_min_ms;
      break;
    }
    if (tx_block_size_ != 0) {
      if (tx_block_remaining_ > 0) {
        --tx_block_remaining_;
      }
      if (tx_block_remaining_ == 0 && tx_offset_ < tx_pdu_.size()) {
        tx_waiting_fc_ = true;
        break;
      }
    }
  }
}

void IsoTp::finishReceive() {
  std::vector<std::uint8_t> pdu = std::move(rx_pdu_);
  rx_pdu_.clear();
  rx_active_ = false;
  if (handler_) {
    handler_(pdu);
  }
}

Client::Client(Config config)
    : config_(config), transport_(config) {
  transport_.setPduHandler([this](const std::vector<std::uint8_t>& pdu) {
    handleResponse(pdu, now_ms_);
  });
}

void Client::setConfig(const Config& config) {
  config_ = config;
  transport_.setConfig(config);
}

void Client::setSender(IsoTp::FrameSender sender) {
  transport_.setSender(std::move(sender));
}

void Client::setResponseHandler(ResponseHandler handler) {
  handler_ = std::move(handler);
}

bool Client::request(const std::vector<std::uint8_t>& pdu,
                     std::uint64_t now_ms) {
  now_ms_ = now_ms;
  if (pending_ || pdu.empty()) {
    return false;
  }
  pending_ = true;
  pending_sid_ = pdu[0];
  request_ms_ = now_ms;
  timeout_ms_ = config_.p2_ms;
  if (!transport_.send(pdu, now_ms)) {
    pending_ = false;
    return false;
  }
  return true;
}

void Client::onFrame(const nba::bus::CanFrame& frame,
                     std::uint64_t now_ms) {
  now_ms_ = now_ms;
  transport_.onFrame(frame, now_ms);
}

void Client::tick(std::uint64_t now_ms) {
  now_ms_ = now_ms;
  transport_.tick(now_ms);
  if (pending_ && now_ms - request_ms_ > timeout_ms_) {
    complete(Result::Timeout, 0, {}, "P2 timeout");
  }
  if (config_.tester_present && !pending_ && !transport_.busy() &&
      now_ms - last_tester_ms_ >= config_.tester_present_ms) {
    last_tester_ms_ = now_ms;
    request({0x3E, 0x80}, now_ms);
  }
}

void Client::handleResponse(const std::vector<std::uint8_t>& pdu,
                            std::uint64_t now_ms) {
  if (!pending_ || pdu.empty()) {
    return;
  }
  if (pdu[0] == 0x7F && pdu.size() >= 3) {
    const std::uint8_t nrc = pdu[2];
    if (nrc == kNrcResponsePending) {
      timeout_ms_ = config_.p2_extended_ms;
      request_ms_ = now_ms;
      return;
    }
    complete(Result::Negative, nrc, pdu, "");
    return;
  }
  complete(Result::Positive, 0, pdu, "");
}

void Client::complete(Result result, std::uint8_t nrc,
                      std::vector<std::uint8_t> data,
                      const std::string& error) {
  if (!pending_) {
    return;
  }
  pending_ = false;

  Response response;
  response.result = result;
  response.nrc = nrc;
  response.data = std::move(data);
  response.error = error;
  if (result == Result::Negative) {
    response.sid =
        response.data.size() > 1 ? response.data[1] : pending_sid_;
  } else {
    response.sid =
        response.data.empty() ? pending_sid_ : response.data[0];
  }
  if (handler_) {
    handler_(response);
  }
}

}  // namespace nba::uds
