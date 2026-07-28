"""Razer's HID feature-report protocol.

The frame layout is common to every Razer peripheral that speaks this protocol.
It was written from the byte layout in docs/razer-protocol.md and verified
against captured traffic; the same format is also documented by the openrazer
project (GPL-2.0), and no code was taken from it. See the Provenance section of
docs/razer-protocol.md.

**The report size is not fixed at 90 bytes.** The keyboard and mouse use 90, but
the Leviathan V2 Pro uses 64, with the identical field layout anchored to both
ends of the frame: the header at the front, and the CRC and reserved byte in the
last two positions. Everything here is therefore parameterised by size. Assuming
90 is what made the Leviathan look like it spoke a different protocol entirely.
"""

from __future__ import annotations

from dataclasses import dataclass

REPORT_SIZE_STANDARD = 90
"""Keyboard, mouse, and most Razer peripherals."""

REPORT_SIZE_COMPACT = 64
"""Leviathan V2 Pro. Confirmed against live Synapse traffic."""

KNOWN_REPORT_SIZES = (REPORT_SIZE_STANDARD, REPORT_SIZE_COMPACT)

HEADER_SIZE = 8
"""Bytes before the argument block."""

TRAILER_SIZE = 2
"""CRC and reserved, always the last two bytes."""

RAZER_VID = 0x1532

STATUS_NEW_COMMAND = 0x00
STATUS_BUSY = 0x01
STATUS_SUCCESS = 0x02
STATUS_FAILURE = 0x03
STATUS_TIMEOUT = 0x04
STATUS_NOT_SUPPORTED = 0x05

STATUS_NAMES = {
    STATUS_NEW_COMMAND: "new_command",
    STATUS_BUSY: "busy",
    STATUS_SUCCESS: "success",
    STATUS_FAILURE: "failure",
    STATUS_TIMEOUT: "timeout",
    STATUS_NOT_SUPPORTED: "not_supported",
}


def arg_capacity(report_size: int) -> int:
    """How many argument bytes fit in a frame of this size."""
    return report_size - HEADER_SIZE - TRAILER_SIZE


def crc(frame: bytes) -> int:
    """XOR of bytes 2 .. size-3.

    Excludes the status and transaction-id bytes at the front and the CRC and
    reserved bytes at the back. Verified against 202/202 captured Leviathan
    frames at size 64 and against captured mouse traffic at size 90.
    """
    value = 0
    for byte in frame[2:len(frame) - TRAILER_SIZE]:
        value ^= byte
    return value


def verify_crc(frame: bytes) -> bool:
    if len(frame) < HEADER_SIZE + TRAILER_SIZE:
        return False
    return frame[len(frame) - TRAILER_SIZE] == crc(frame)


@dataclass
class RazerReport:
    """One Razer control frame.

    Wire layout, for a frame of `size` bytes:
        0           status
        1           transaction_id
        2..3        remaining_packets (big endian)
        4           protocol_type
        5           data_size
        6           command_class
        7           command_id
        8..size-3   arguments
        size-2      crc
        size-1      reserved
    """

    command_class: int
    command_id: int
    arguments: bytes = b""
    status: int = STATUS_NEW_COMMAND
    transaction_id: int = 0x3F
    remaining_packets: int = 0
    protocol_type: int = 0x00
    data_size: int | None = None
    reserved: int = 0x00
    report_size: int = REPORT_SIZE_STANDARD
    crc_ok: bool | None = None
    """Set when parsing a reply; None for frames we built ourselves."""

    def to_bytes(self, report_size: int | None = None) -> bytes:
        size = report_size if report_size is not None else self.report_size
        capacity = arg_capacity(size)

        args = bytes(self.arguments)
        if len(args) > capacity:
            raise ValueError(
                f"arguments too long for a {size}-byte report: "
                f"{len(args)} > {capacity}")

        declared = len(args) if self.data_size is None else self.data_size
        frame = bytearray(size)
        frame[0] = self.status
        frame[1] = self.transaction_id
        frame[2] = (self.remaining_packets >> 8) & 0xFF
        frame[3] = self.remaining_packets & 0xFF
        frame[4] = self.protocol_type
        frame[5] = declared
        frame[6] = self.command_class
        frame[7] = self.command_id
        frame[HEADER_SIZE:HEADER_SIZE + len(args)] = args
        frame[size - 2] = crc(frame)
        frame[size - 1] = self.reserved
        return bytes(frame)

    @classmethod
    def from_bytes(cls, raw: bytes) -> "RazerReport":
        size = len(raw)
        if size < HEADER_SIZE + TRAILER_SIZE:
            raise ValueError(f"frame too short: {size} bytes")

        declared = raw[5]
        capacity = arg_capacity(size)
        return cls(
            status=raw[0],
            transaction_id=raw[1],
            remaining_packets=(raw[2] << 8) | raw[3],
            protocol_type=raw[4],
            data_size=declared,
            command_class=raw[6],
            command_id=raw[7],
            arguments=raw[HEADER_SIZE:HEADER_SIZE + min(declared, capacity)],
            reserved=raw[size - 1],
            report_size=size,
            crc_ok=(raw[size - 2] == crc(raw)),
        )

    @property
    def status_name(self) -> str:
        return STATUS_NAMES.get(self.status, f"unknown(0x{self.status:02X})")

    def describe(self) -> str:
        return (
            f"class=0x{self.command_class:02X} id=0x{self.command_id:02X} "
            f"tid=0x{self.transaction_id:02X} size={self.data_size} "
            f"status={self.status_name} args={bytes(self.arguments).hex(' ') or '-'}"
        )
