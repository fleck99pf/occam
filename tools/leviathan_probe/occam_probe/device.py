"""Talking to a Razer control interface over HID feature reports.

The exchange is always the same shape: SetFeature writes a request frame, then
after a short settle delay GetFeature reads the device's reply back out of the
same buffer. The reply echoes the command class/id and carries a status byte.

Report size varies by device -- see razer.py. It is discovered from the HID
descriptor rather than assumed, so a device is never probed at the wrong size.
"""

from __future__ import annotations

import time
from dataclasses import dataclass

from . import winhid
from .razer import KNOWN_REPORT_SIZES, RazerReport

# Razer devices disagree about which transaction id they answer on, and it is
# not derivable from the descriptors. These are the values openrazer uses across
# its device table; the probe sweeps them when the right one is unknown.
COMMON_TRANSACTION_IDS = (0x3F, 0x1F, 0xFF, 0x9F, 0x8F)

DEFAULT_SETTLE = 0.03
"""Seconds between SetFeature and GetFeature. Too short and the device replies busy."""


class RazerProtocolError(RuntimeError):
    pass


@dataclass
class ControlInterface:
    """A HID collection whose feature-report size matches a Razer control frame."""

    interface: winhid.HidInterface

    @property
    def path(self) -> str:
        return self.interface.path

    @property
    def buffer_size(self) -> int:
        """Feature buffer size including the leading report-id byte."""
        return self.interface.feature_len

    @property
    def report_size(self) -> int:
        """Frame size excluding the report-id byte."""
        return self.buffer_size - 1

    def __str__(self) -> str:
        return f"{self.interface.describe()}  report_size={self.report_size}"


def find_control_interfaces(vendor_id: int, product_id: int | None = None
                            ) -> list[ControlInterface]:
    """HID collections whose feature-report length matches a known Razer frame.

    The feature buffer is the frame plus one report-id byte, so a 90-byte device
    reports 91 and a 64-byte device reports 65. Both are accepted: keying only on
    91 is what previously made the Leviathan appear to have no control interface.
    """
    accepted = {size + 1 for size in KNOWN_REPORT_SIZES}
    matches = [
        ControlInterface(iface)
        for iface in winhid.enumerate_interfaces(vendor_id, product_id)
        if iface.feature_len in accepted
    ]
    # Prefer collections we can actually open for writing.
    matches.sort(key=lambda c: c.interface.open_error != 0)
    return matches


def describe_candidates(vendor_id: int, product_id: int | None = None) -> str:
    """Human-readable list of what `find_control_interfaces` rejected and why."""
    lines = []
    for iface in winhid.enumerate_interfaces(vendor_id, product_id):
        if iface.feature_len == 0:
            continue
        known = iface.feature_len - 1 in KNOWN_REPORT_SIZES
        note = "known Razer frame size" if known else "unrecognised frame size"
        lines.append(f"  {iface.describe()}  -> {note}")
    return "\n".join(lines) if lines else "  (no collection exposes a feature report)"


class RazerDevice:
    """Open handle to one Razer control interface."""

    def __init__(self, path: str, buffer_size: int, settle: float = DEFAULT_SETTLE):
        if buffer_size < 2:
            raise ValueError(f"implausible feature buffer size {buffer_size}")
        self.path = path
        self.buffer_size = buffer_size
        self.report_size = buffer_size - 1
        self.settle = settle
        self._handle = winhid.open_device(path, writable=True)

    def close(self) -> None:
        if self._handle is not None:
            winhid.close_device(self._handle)
            self._handle = None

    def __enter__(self) -> "RazerDevice":
        return self

    def __exit__(self, *exc) -> None:
        self.close()

    def read_raw(self) -> bytes:
        """Read the feature report without writing first.

        Returns the frame with the report-id byte stripped. Used by the sniffer
        to observe whatever transaction the device last handled.
        """
        return winhid.get_feature(self._handle, self.buffer_size)[1:]

    def send(self, report: RazerReport, read_reply: bool = True) -> RazerReport | None:
        """Write a request; optionally read the reply back.

        Returns None when `read_reply` is False. Raises OSError if the device
        rejects the write, which is the normal signal that a transaction id or
        command is not supported.
        """
        payload = report.to_bytes(self.report_size)
        winhid.set_feature(self._handle, b"\x00" + payload)

        if not read_reply:
            return None

        time.sleep(self.settle)
        body = self.read_raw()
        if len(body) != self.report_size:
            raise RazerProtocolError(
                f"short reply: {len(body)} bytes, expected {self.report_size}")
        return RazerReport.from_bytes(body)
