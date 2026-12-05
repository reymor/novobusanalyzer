"""Minimal UDS responder for exercising the ImGui diagnostic console.

Test tooling only; not part of the application.
"""

import can

VIN = b"WVWZZZ1JZXW000001"
REQUEST_ID = 0x7E0
RESPONSE_ID = 0x7E8


def send_iso_tp(bus, payload: bytes) -> None:
    if len(payload) <= 7:
        data = bytes([len(payload)] + list(payload) + [0] * (7 - len(payload)))
        bus.send(can.Message(arbitration_id=RESPONSE_ID, data=data,
                             is_extended_id=False))
        return

    length = len(payload)
    first = payload[:6]
    data = bytes([0x10 | ((length >> 8) & 0x0F), length & 0xFF] + list(first) +
                 [0] * (6 - len(first)))
    bus.send(can.Message(arbitration_id=RESPONSE_ID, data=data,
                         is_extended_id=False))
    offset = 6
    sequence = 1
    while offset < length:
        chunk = payload[offset:offset + 7]
        data = bytes([0x20 | sequence] + list(chunk) + [0] * (7 - len(chunk)))
        bus.send(can.Message(arbitration_id=RESPONSE_ID, data=data,
                             is_extended_id=False))
        offset += 7
        sequence = (sequence + 1) & 0x0F


def main() -> None:
    bus = can.Bus(interface="socketcan", channel="vcan0")
    while True:
        message = bus.recv(1.0)
        if message is None or message.arbitration_id != REQUEST_ID:
            continue
        data = list(message.data)
        kind = data[0] >> 4
        if kind == 3:  # flow control from the tester, ignore
            continue
        if kind == 0:
            length = data[0] & 0x0F
            pdu = bytes(data[1:1 + length])
        elif kind == 1:
            length = ((data[0] & 0x0F) << 8) | data[1]
            pdu = bytes(data[2:])
            bus.send(can.Message(arbitration_id=RESPONSE_ID,
                                 data=bytes([0x30, 0, 0, 0, 0, 0, 0, 0]),
                                 is_extended_id=False))
            while len(pdu) < length:
                cf = bus.recv(1.0)
                if cf is not None and cf.arbitration_id == REQUEST_ID:
                    pdu += bytes(cf.data[1:])
            pdu = pdu[:length]
        else:
            continue
        if not pdu:
            continue

        sid = pdu[0]
        if sid == 0x10:
            response = bytes([0x50, pdu[1]])
        elif sid == 0x3E:
            response = bytes([0x7E, 0x00])
        elif sid == 0x22:
            did = bytes(pdu[1:3])
            response = b"\x62\xF1\x90" + VIN if did == b"\xF1\x90" \
                else b"\x7F\x22\x31"
        elif sid == 0x2E:
            response = bytes([0x6E, pdu[1], pdu[2]])
        elif sid == 0x31:
            response = b"\x71" + bytes(pdu[1:4])
        elif sid == 0x27:
            response = b"\x67" + bytes(pdu[1:]) + b"\x00" * 4
        else:
            response = bytes([0x7F, sid, 0x11])
        send_iso_tp(bus, response)


if __name__ == "__main__":
    main()
