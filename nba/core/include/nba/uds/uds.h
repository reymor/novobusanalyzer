#ifndef NBA_CORE_INCLUDE_NBA_UDS_UDS_H_
#define NBA_CORE_INCLUDE_NBA_UDS_UDS_H_

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "nba/bus/can_frame.h"

namespace nba::uds {

struct Config {
  std::uint32_t request_id = 0x7E0;
  std::uint32_t response_id = 0x7E8;
  bool extended_id = false;
  std::uint8_t channel = 1;

  std::uint8_t block_size = 0;
  std::uint8_t st_min_ms = 0;
  std::uint8_t padding_byte = 0x00;
  bool wait_for_flow_control = true;

  std::uint32_t p2_ms = 1000;
  std::uint32_t p2_extended_ms = 5000;
  bool tester_present = false;
  std::uint32_t tester_present_ms = 2000;
};

enum class Result {
  Pending = 0,
  Positive,
  Negative,
  Timeout,
  TransportError,
};

struct Response {
  Result result = Result::Pending;
  std::uint8_t sid = 0;
  std::uint8_t nrc = 0;
  std::vector<std::uint8_t> data;
  std::string error;
};

const char* nrcText(std::uint8_t nrc);
const char* serviceName(std::uint8_t sid);

std::string bytesToHex(const std::vector<std::uint8_t>& bytes,
                       bool with_prefix = true);
bool parseHex(const std::string& text, std::vector<std::uint8_t>& bytes);

// ISO-TP (ISO 15765-2) client transport over classic CAN.
class IsoTp {
 public:
  using FrameSender = std::function<bool(const nba::bus::CanFrame&)>;
  using PduHandler = std::function<void(const std::vector<std::uint8_t>&)>;

  explicit IsoTp(Config config = {});

  void setConfig(const Config& config);
  const Config& config() const { return config_; }
  void setSender(FrameSender sender);
  void setPduHandler(PduHandler handler);

  bool send(const std::vector<std::uint8_t>& pdu, std::uint64_t now_ms);
  void onFrame(const nba::bus::CanFrame& frame, std::uint64_t now_ms);
  void tick(std::uint64_t now_ms);

  bool busy() const { return tx_active_ || rx_active_; }
  const std::string& lastError() const { return error_; }

 private:
  bool sendFrame(const std::array<std::uint8_t, 8>& data);
  void finishReceive();

  Config config_;
  FrameSender sender_;
  PduHandler handler_;
  std::string error_;

  // Transmit state.
  std::vector<std::uint8_t> tx_pdu_;
  std::size_t tx_offset_ = 0;
  std::uint8_t tx_sequence_ = 1;
  std::uint8_t tx_block_size_ = 0;
  std::uint8_t tx_block_remaining_ = 0;
  bool tx_waiting_fc_ = false;
  bool tx_active_ = false;
  std::uint64_t tx_next_ms_ = 0;

  // Receive state.
  std::vector<std::uint8_t> rx_pdu_;
  std::size_t rx_expected_ = 0;
  std::uint8_t rx_sequence_ = 1;
  bool rx_active_ = false;
};

// UDS client on top of the ISO-TP transport.
class Client {
 public:
  using ResponseHandler = std::function<void(const Response&)>;

  explicit Client(Config config = {});

  void setConfig(const Config& config);
  const Config& config() const { return config_; }
  void setSender(IsoTp::FrameSender sender);
  void setResponseHandler(ResponseHandler handler);

  bool request(const std::vector<std::uint8_t>& pdu, std::uint64_t now_ms);
  void onFrame(const nba::bus::CanFrame& frame, std::uint64_t now_ms);
  void tick(std::uint64_t now_ms);

  bool busy() const { return pending_ || transport_.busy(); }
  const std::string& lastError() const { return transport_.lastError(); }

 private:
  void handleResponse(const std::vector<std::uint8_t>& pdu,
                      std::uint64_t now_ms);
  void complete(Result result, std::uint8_t nrc, std::vector<std::uint8_t> data,
                const std::string& error);

  Config config_;
  IsoTp transport_;
  ResponseHandler handler_;

  bool pending_ = false;
  std::uint8_t pending_sid_ = 0;
  std::uint64_t request_ms_ = 0;
  std::uint32_t timeout_ms_ = 0;
  std::uint64_t last_tester_ms_ = 0;
  std::uint64_t now_ms_ = 0;
};

}  // namespace nba::uds

#endif  // NBA_CORE_INCLUDE_NBA_UDS_UDS_H_
