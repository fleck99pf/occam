"""Talking to a Razer control interface over HID feature reports.

The exchange is always the same shape: SetFeature writes a 90-byte request,
then after a short settle delay GetFeature reads the device's reply back out of
the same buffer. The reply echoes the command class/id and carries a status byte.
"""

from __future__ import annotations

import time
from dataclasses import dataclass

from . import winhid
from .razer import REPORT_SIZE, RazerReport

# 90-byte payload plus the leading HID report-ID byte.
FEATURE_BUFFER_SIZE = REPORT_SIZE + 1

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
    """A HID collection that looks like it speaks the Razer report protocol."""

    interface: winhid.HidInterface

    @property
    def path(self) -> str:
        return self.interface.path

    def __str__(self) -> str:
        return self.interface.describe()


def find_control_interfaces(vendor_id: int, product_id: int | None = None
                            ) -> list[ControlInterface]:
    """HID collections whose feature-report length matches a Razer control frame.

    A 91-byte feature report is the protocol's signature: 90 payload bytes plus
    the report id. Nothing else on these devices uses that size.
    """
    matches = [
        ControlInterface(iface)
        for iface in winhid.enumerate_interfaces(vendor_id, product_id)
        if iface.feature_len == FEATURE_BUFFER_SIZE
    ]
    # Prefer collections we can actually open for writing.
    matches.sort(key=lambda c: c.interface.open_error != 0)
    return matches


class RazerDevice:
    """Open handle to one Razer control interface."""

    def __init__(self, path: str, settle: float = DEFAULT_SETTLE):
        self.path = path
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

        Returns the 90-byte payload with the report-id byte stripped. Used by the
        sniffer to observe whatever transaction the device last handled.
        """
        return winhid.get_feature(self._handle, FEATURE_BUFFER_SIZE)[1:]

    def send(self, report: RazerReport, read_reply: bool = True) -> RazerReport | None:
        """Write a request; optionally read the reply back.

        Returns None when `read_reply` is False. Raises OSError if the device
        rejects the write, which is the normal signal that a transaction id or
        command is not supported.
        """
        payload = report.to_bytes()
        winhid.set_feature(self._handle, b"\x00" + payload)

        if not read_reply:
            return None

        time.sleep(self.settle)
        raw = winhid.get_feature(self._handle, FEATURE_BUFFER_SIZE)
        body = raw[1:]  # strip the report id
        if len(body) != REPORT_SIZE:
            raise RazerProtocolError(f"short reply: {len(body)} bytes")
        return RazerReport.from_bytes(body)
