#!/usr/bin/env python3
"""Generate deterministic CAN traces for replay and parser tests.

This script is test tooling only. The application itself stays C++.

It produces the same frame sequence in Vector ASCII (.asc) and Vector
Binary Logging (.blf), so the C++ parsers and the replay engine can be
checked against both formats. Timestamps and payloads are fixed, so the
output is reproducible.

Optionally the same frames can be sent on a SocketCAN interface (for
example vcan0) to exercise the SocketCAN driver end to end.
"""

from __future__ import annotations

import argparse
import random
import time
from dataclasses import dataclass
from pathlib import Path
from typing import Iterable

import can

# A message in the BUSMASTER example database (Examples/TestAutomation/
# CAN_Database.dbf) uses this id, so the generated trace can be decoded
# with that database.
DBF_MESSAGE_ID = 0x7B

DEFAULT_FRAMES = "can_trace"


@dataclass(frozen=True)
class FrameSpec:
    """Periodic frame description used by the generator."""

    arbitration_id: int
    extended: bool
    channel: int
    period: float
    count: int
    offset: float = 0.0


def _payload(index: int, dlc: int, rng: random.Random) -> bytes:
    """Build a deterministic payload of ``dlc`` bytes for ``index``."""
    if dlc == 0:
        return b""
    if index % 5 == 0:
        # Reproducible pseudo random bytes, so the trace is not all zeros.
        return bytes(rng.randrange(256) for _ in range(dlc))
    return bytes(((index * 7) + (i * 13)) & 0xFF for i in range(dlc))


def build_frames() -> list[can.Message]:
    """Return the deterministic frame sequence sorted by timestamp."""
    specs = [
        # CAN database message: voltage + rpm.
        FrameSpec(DBF_MESSAGE_ID, False, 1, period=0.010, count=200),
        # Regular traffic on channel 1.
        FrameSpec(0x100, False, 1, period=0.010, count=200),
        # Regular traffic on channel 2.
        FrameSpec(0x101, False, 2, period=0.020, count=100),
        # Extended identifier (29 bit).
        FrameSpec(0x18FF50E5, True, 2, period=0.050, count=40),
        # Varying data length, to exercise the DLC handling.
        FrameSpec(0x200, False, 1, period=0.030, count=66),
    ]

    rng = random.Random(1234)
    # (timestamp, order, message) so equal timestamps sort deterministically.
    staged: list[tuple[float, int, can.Message]] = []
    order = 0

    for spec in specs:
        for index in range(spec.count):
            timestamp = spec.offset + index * spec.period
            if spec.arbitration_id == DBF_MESSAGE_ID:
                dlc = 8
                data = bytearray(8)
                data[0] = (index * 7) & 0xFF
                rpm = 1000 + index * 10
                data[1] = rpm & 0xFF
                data[2] = (rpm >> 8) & 0xFF
            elif spec.arbitration_id == 0x200:
                dlc = index % 9
                data = _payload(index, dlc, rng)
            else:
                dlc = 8
                data = _payload(index, dlc, rng)

            message = can.Message(
                timestamp=timestamp,
                arbitration_id=spec.arbitration_id,
                is_extended_id=spec.extended,
                is_fd=False,
                channel=spec.channel,
                dlc=dlc,
                data=bytes(data),
            )
            staged.append((timestamp, order, message))
            order += 1

    staged.sort(key=lambda item: (item[0], item[1]))
    return [message for _, _, message in staged]


def write_trace(path: Path, frames: Iterable[can.Message]) -> None:
    """Write ``frames`` to ``path``, choosing the writer by extension."""
    suffix = path.suffix.lower()
    if suffix == ".asc":
        writer = can.ASCWriter(str(path))
    elif suffix == ".blf":
        writer = can.BLFWriter(str(path))
    else:
        raise ValueError(f"unsupported trace extension: {path.suffix}")

    with writer:
        for message in frames:
            writer.on_message_received(message)

    if suffix == ".asc":
        # python-can stamps the current date into the header. Replace it so the
        # generated test data is byte-for-byte reproducible.
        lines = path.read_text(encoding="utf-8").splitlines()
        for index, line in enumerate(lines):
            if line.startswith("date "):
                lines[index] = "date Thu Jan 01 12:00:00 AM 1970"
                break
        path.write_text("\n".join(lines) + "\n", encoding="utf-8")


def send_frames(
    frames: Iterable[can.Message], interface: str, channel: str, timing: bool
) -> None:
    """Send the frames on a SocketCAN bus, optionally at trace speed."""
    bus = can.Bus(interface=interface, channel=channel)
    started = time.monotonic()
    try:
        for message in frames:
            if timing:
                delay = started + message.timestamp - time.monotonic()
                if delay > 0:
                    time.sleep(delay)
            outgoing = can.Message(
                arbitration_id=message.arbitration_id,
                is_extended_id=message.is_extended_id,
                is_fd=message.is_fd,
                data=message.data,
            )
            bus.send(outgoing)
    finally:
        bus.shutdown()


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--out",
        type=Path,
        default=Path(__file__).resolve().parent,
        help="output directory (default: directory of this script)",
    )
    parser.add_argument(
        "--name",
        default=DEFAULT_FRAMES,
        help="base file name without extension (default: %(default)s)",
    )
    parser.add_argument(
        "--send",
        metavar="INTERFACE",
        help="also send the frames on this SocketCAN interface (e.g. vcan0)",
    )
    parser.add_argument(
        "--no-timing",
        action="store_true",
        help="send as fast as possible instead of trace speed",
    )
    args = parser.parse_args()

    frames = build_frames()
    args.out.mkdir(parents=True, exist_ok=True)

    asc_path = args.out / f"{args.name}.asc"
    blf_path = args.out / f"{args.name}.blf"
    write_trace(asc_path, frames)
    write_trace(blf_path, frames)

    print(f"{len(frames)} frames")
    print(f"  {asc_path}")
    print(f"  {blf_path}")

    if args.send:
        send_frames(frames, "socketcan", args.send, timing=not args.no_timing)
        print(f"sent {len(frames)} frames on {args.send}")

    return 0


if __name__ == "__main__":
    raise SystemExit(main())
