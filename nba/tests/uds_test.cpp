// Verify ISO-TP segmentation and the UDS client state machine.

#include <cstdint>
#include <iostream>
#include <string>
#include <vector>

#include "nba/uds/uds.h"

namespace {

bool check(bool condition, const char* message) {
  if (!condition) {
    std::cerr << message << '\n';
    return false;
  }
  return true;
}

nba::bus::CanFrame responseFrame(std::initializer_list<std::uint8_t> bytes) {
  nba::bus::CanFrame frame;
  frame.id = 0x7E8;
  frame.dlc = 8;
  std::size_t i = 0;
  for (std::uint8_t byte : bytes) {
    if (i < frame.data.size()) {
      frame.data[i++] = byte;
    }
  }
  return frame;
}

}  // namespace

int main() {
  // ISO-TP: send a 20-byte PDU through two connected transports.
  {
    nba::uds::Config sender_config;
    sender_config.request_id = 0x700;
    sender_config.response_id = 0x701;
    sender_config.st_min_ms = 0;

    nba::uds::Config receiver_config = sender_config;
    receiver_config.request_id = 0x701;
    receiver_config.response_id = 0x700;

    nba::uds::IsoTp sender(sender_config);
    nba::uds::IsoTp receiver(receiver_config);

    std::uint64_t now = 0;
    sender.setSender([&](const nba::bus::CanFrame& frame) {
      receiver.onFrame(frame, now);
      return true;
    });
    receiver.setSender([&](const nba::bus::CanFrame& frame) {
      sender.onFrame(frame, now);
      return true;
    });

    std::vector<std::uint8_t> received;
    receiver.setPduHandler([&](const std::vector<std::uint8_t>& pdu) {
      received = pdu;
    });

    std::vector<std::uint8_t> pdu(20);
    for (std::size_t i = 0; i < pdu.size(); ++i) {
      pdu[i] = static_cast<std::uint8_t>(i);
    }
    if (!check(sender.send(pdu, now), "ISO-TP send failed")) {
      return 1;
    }
    for (int i = 0; i < 100 && received.empty(); ++i) {
      sender.tick(now);
      receiver.tick(now);
      ++now;
    }
    if (!check(received == pdu, "ISO-TP reassembly mismatch")) {
      std::cerr << "received " << nba::uds::bytesToHex(received, false)
                << " size " << received.size() << "\nexpected "
                << nba::uds::bytesToHex(pdu, false) << " size " << pdu.size()
                << '\n';
      return 2;
    }
  }

  // UDS positive, negative and pending responses.
  {
    nba::uds::Config config;
    config.request_id = 0x7E0;
    config.response_id = 0x7E8;
    config.p2_ms = 100;

    nba::uds::Client client(config);
    std::vector<nba::bus::CanFrame> sent;
    std::vector<nba::uds::Response> responses;
    client.setSender([&](const nba::bus::CanFrame& frame) {
      sent.push_back(frame);
      return true;
    });
    client.setResponseHandler([&](const nba::uds::Response& response) {
      responses.push_back(response);
    });

    if (!check(client.request({0x10, 0x03}, 0), "request 10 03 failed")) {
      return 3;
    }
    if (!check(sent.size() == 1 && sent[0].data[0] == 0x02 &&
                   sent[0].data[1] == 0x10 && sent[0].data[2] == 0x03,
               "unexpected single-frame request")) {
      return 4;
    }
    client.onFrame(responseFrame({0x02, 0x50, 0x03}), 1);
    if (!check(responses.size() == 1 &&
                   responses[0].result == nba::uds::Result::Positive &&
                   responses[0].sid == 0x50,
               "positive response mismatch")) {
      return 5;
    }

    client.request({0x22, 0xF1, 0x90}, 2);
    client.onFrame(responseFrame({0x03, 0x7F, 0x22, 0x31}), 3);
    if (!check(responses.size() == 2 &&
                   responses[1].result == nba::uds::Result::Negative &&
                   responses[1].nrc == 0x31,
               "negative response mismatch")) {
      return 6;
    }

    client.request({0x22, 0xF1, 0x90}, 4);
    client.onFrame(responseFrame({0x03, 0x7F, 0x22, 0x78}), 5);
    if (!check(responses.size() == 2, "pending response should not complete")) {
      return 7;
    }
    client.onFrame(responseFrame({0x03, 0x62, 0xF1, 0x90}), 6);
    if (!check(responses.size() == 3 &&
                   responses[2].result == nba::uds::Result::Positive,
               "pending then positive mismatch")) {
      return 8;
    }

    client.request({0x10, 0x01}, 100);
    client.tick(300);
    if (!check(responses.size() == 4 &&
                   responses[3].result == nba::uds::Result::Timeout,
               "timeout response mismatch")) {
      return 9;
    }
  }

  return 0;
}
