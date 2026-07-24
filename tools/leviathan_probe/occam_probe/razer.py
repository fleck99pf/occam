"""Razer's 90-byte HID feature-report protocol.

The frame layout below is common to every Razer peripheral that speaks the
"Razer report" protocol, and is documented by the openrazer project (GPL-2.0)
from its own reverse engineering. Only the wire format is reproduced here --
the structure is a fact about the device, not code copied from that project.

What is NOT known for the Leviathan V2 Pro is which command class/id select the
LED effects, and how its zones are addressed. That is what the probe is for.
"""

from __future__ import annotations

from dataclasses import dataclass

REPORT_SIZE = 90
"""Payload size of a Razer report, excluding the leading HID report-ID byte."""

ARG_SIZE = 80

RAZER_VID = 0x1532

# Observed status values in the reply to a feature-get after a feature-set.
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


@dataclass
class RazerReport:
    """One 90-byte Razer control frame.

    Wire layout:
        0       status
        1       transaction_id
        2..3    remaining_packets (big endian)
        4       protocol_type
        5       data_size
        6       command_class
        7       command_id
        8..87   arguments
        88      crc
        89      reserved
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
    crc_ok: bool | None = None
    """Set when parsing a reply; None for frames we built ourselves."""

    def to_bytes(self) -> bytes:
        args = bytes(self.arguments)
        if len(args) > ARG_SIZE:
            raise ValueError(f"arguments too long: {len(args)} > {ARG_SIZE}")

        size = len(args) if self.data_size is None else self.data_size
        frame = bytearray(REPORT_SIZE)
        frame[0] = self.status
        frame[1] = self.transaction_id
        frame[2] = (self.remaining_packets >> 8) & 0xFF
        frame[3] = self.remaining_packets & 0xFF
        frame[4] = self.protocol_type
        frame[5] = size
        frame[6] = self.command_class
        frame[7] = self.command_id
        frame[8:8 + len(args)] = args
        frame[88] = crc(frame)
        frame[89] = self.reserved
        return bytes(frame)

    @classmethod
    def from_bytes(cls, raw: bytes) -> "RazerReport":
        if len(raw) != REPORT_SIZE:
            raise ValueError(f"expected {REPORT_SIZE} bytes, got {len(raw)}")
        size = raw[5]
        return cls(
            status=raw[0],
            transaction_id=raw[1],
            remaining_packets=(raw[2] << 8) | raw[3],
            protocol_type=raw[4],
            data_size=size,
            command_class=raw[6],
            command_id=raw[7],
            arguments=raw[8:8 + min(size, ARG_SIZE)],
            reserved=raw[89],
            crc_ok=(raw[88] == crc(raw)),
        )

    @property
    def status_name(self) -> str:
        return STATUS_NAMES.get(self.status, f"unknown(0x{self.status:02X})")

    def describe(self) -> str:
        return (
            f"class=0x{self.command_class:02X} id=0x{self.command_id:02X} "
            f"tid=0x{self.transaction_id:02X} size={self.data_size} "
            f"status={self.status_name} args={self.arguments.hex(' ') or '-'}"
        )


def crc(frame: bytes) -> int:
    """XOR of bytes 2..87 -- excludes status, transaction id, crc and reserved."""
    value = 0
    for byte in frame[2:88]:
        value ^= byte
    return value


def verify_crc(frame: bytes) -> bool:
    if len(frame) != REPORT_SIZE:
        return False
    return frame[88] == crc(frame)
