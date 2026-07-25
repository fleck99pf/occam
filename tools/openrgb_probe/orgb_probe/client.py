"""A read-only OpenRGB SDK client, just enough to inspect the server.

The production controller talks to OpenRGB from C++ (Phase 2). This exists to
answer the questions that have to be settled before writing that client: which
devices the server actually claims, how its zones and LEDs are laid out, and
which protocol version to pin against.

Wire format: every message is a 16-byte header -- magic "ORGB", device index,
packet id, payload size -- followed by the payload. Strings are a u16 length
followed by that many bytes, including a trailing NUL.
"""

from __future__ import annotations

import socket
import struct
from dataclasses import dataclass, field

MAGIC = b"ORGB"
HEADER = struct.Struct("<4sIII")
DEFAULT_PORT = 6742

PKT_REQUEST_CONTROLLER_COUNT = 0
PKT_REQUEST_CONTROLLER_DATA = 1
PKT_REQUEST_PROTOCOL_VERSION = 40
PKT_SET_CLIENT_NAME = 50

# Highest protocol version this parser understands. The server negotiates down
# to the lower of the two, so asking for more than we can parse is a bug.
CLIENT_PROTOCOL_VERSION = 4

DEVICE_TYPES = {
    0: "motherboard", 1: "dram", 2: "gpu", 3: "cooler", 4: "ledstrip",
    5: "keyboard", 6: "mouse", 7: "mousemat", 8: "headset", 9: "hedsetstand",
    10: "gamepad", 11: "light", 12: "speaker", 13: "virtual", 14: "storage",
    15: "case", 16: "microphone", 17: "accessory", 18: "keypad", 19: "unknown",
}

ZONE_TYPES = {0: "single", 1: "linear", 2: "matrix"}


class ProtocolError(RuntimeError):
    pass


@dataclass
class Mode:
    name: str
    value: int
    flags: int
    color_mode: int


@dataclass
class Zone:
    name: str
    type: int
    leds_min: int
    leds_max: int
    leds_count: int
    matrix_height: int = 0
    matrix_width: int = 0

    @property
    def type_name(self) -> str:
        return ZONE_TYPES.get(self.type, f"type{self.type}")

    @property
    def is_matrix(self) -> bool:
        return self.matrix_height > 0 and self.matrix_width > 0


@dataclass
class Device:
    index: int
    type: int
    name: str
    vendor: str
    description: str
    version: str
    serial: str
    location: str
    active_mode: int
    modes: list[Mode] = field(default_factory=list)
    zones: list[Zone] = field(default_factory=list)
    leds: list[str] = field(default_factory=list)

    @property
    def type_name(self) -> str:
        return DEVICE_TYPES.get(self.type, f"type{self.type}")

    @property
    def led_count(self) -> int:
        return len(self.leds)

    @property
    def has_direct_mode(self) -> bool:
        """Direct mode is what an external animation engine needs.

        Without it, every frame is a mode change the device may persist to
        flash -- which wears it out and is far too slow for a tick loop.
        """
        return any(m.name.lower() == "direct" for m in self.modes)


class _Reader:
    """Sequential reader over a payload buffer."""

    def __init__(self, data: bytes):
        self.data = data
        self.pos = 0

    def take(self, count: int) -> bytes:
        if self.pos + count > len(self.data):
            raise ProtocolError(
                f"payload underrun: wanted {count} at {self.pos}, "
                f"have {len(self.data) - self.pos}")
        chunk = self.data[self.pos:self.pos + count]
        self.pos += count
        return chunk

    def u8(self) -> int:
        return self.take(1)[0]

    def u16(self) -> int:
        return struct.unpack("<H", self.take(2))[0]

    def u32(self) -> int:
        return struct.unpack("<I", self.take(4))[0]

    def s32(self) -> int:
        return struct.unpack("<i", self.take(4))[0]

    def string(self) -> str:
        length = self.u16()
        raw = self.take(length)
        return raw.split(b"\x00", 1)[0].decode("utf-8", "replace")


class OpenRGBClient:
    def __init__(self, host: str = "127.0.0.1", port: int = DEFAULT_PORT,
                 name: str = "occam-probe", timeout: float = 5.0):
        self.sock = socket.create_connection((host, port), timeout=timeout)
        self.protocol_version = 0
        self._send(PKT_SET_CLIENT_NAME, name.encode("utf-8") + b"\x00")
        self.protocol_version = self._negotiate_version()

    def close(self) -> None:
        self.sock.close()

    def __enter__(self) -> "OpenRGBClient":
        return self

    def __exit__(self, *exc) -> None:
        self.close()

    def _send(self, packet_id: int, payload: bytes = b"", device: int = 0) -> None:
        self.sock.sendall(HEADER.pack(MAGIC, device, packet_id, len(payload)) + payload)

    def _recv_exact(self, count: int) -> bytes:
        chunks = []
        remaining = count
        while remaining:
            chunk = self.sock.recv(remaining)
            if not chunk:
                raise ProtocolError("server closed the connection")
            chunks.append(chunk)
            remaining -= len(chunk)
        return b"".join(chunks)

    def _recv(self) -> tuple[int, int, bytes]:
        magic, device, packet_id, size = HEADER.unpack(self._recv_exact(HEADER.size))
        if magic != MAGIC:
            raise ProtocolError(f"bad magic {magic!r}")
        return device, packet_id, self._recv_exact(size) if size else b""

    def _negotiate_version(self) -> int:
        self._send(PKT_REQUEST_PROTOCOL_VERSION,
                   struct.pack("<I", CLIENT_PROTOCOL_VERSION))
        try:
            _, packet_id, payload = self._recv()
        except (ProtocolError, socket.timeout):
            # Servers older than protocol 1 do not implement the request at all.
            return 0
        if packet_id != PKT_REQUEST_PROTOCOL_VERSION or len(payload) < 4:
            return 0
        server = struct.unpack("<I", payload[:4])[0]
        return min(server, CLIENT_PROTOCOL_VERSION)

    def controller_count(self) -> int:
        self._send(PKT_REQUEST_CONTROLLER_COUNT)
        _, packet_id, payload = self._recv()
        if packet_id != PKT_REQUEST_CONTROLLER_COUNT:
            raise ProtocolError(f"unexpected packet {packet_id}")
        return struct.unpack("<I", payload)[0]

    def controller(self, index: int) -> Device:
        payload = struct.pack("<I", self.protocol_version)
        self._send(PKT_REQUEST_CONTROLLER_DATA, payload, device=index)
        _, packet_id, data = self._recv()
        if packet_id != PKT_REQUEST_CONTROLLER_DATA:
            raise ProtocolError(f"unexpected packet {packet_id}")
        return self._parse_controller(index, data)

    def devices(self) -> list[Device]:
        return [self.controller(i) for i in range(self.controller_count())]

    def _parse_controller(self, index: int, data: bytes) -> Device:
        r = _Reader(data)
        r.u32()  # total size, already known from the header
        dev_type = r.s32()
        name = r.string()
        vendor = r.string() if self.protocol_version >= 1 else ""
        description = r.string()
        version = r.string()
        serial = r.string()
        location = r.string()

        num_modes = r.u16()
        active_mode = r.s32()
        modes = []
        for _ in range(num_modes):
            mode_name = r.string()
            value = r.s32()
            flags = r.u32()
            r.u32()  # speed_min
            r.u32()  # speed_max
            if self.protocol_version >= 3:
                r.u32()  # brightness_min
                r.u32()  # brightness_max
            r.u32()  # colors_min
            r.u32()  # colors_max
            r.u32()  # speed
            if self.protocol_version >= 3:
                r.u32()  # brightness
            r.u32()  # direction
            color_mode = r.u32()
            for _ in range(r.u16()):
                r.u32()  # mode colors
            modes.append(Mode(mode_name, value, flags, color_mode))

        zones = []
        for _ in range(r.u16()):
            zone_name = r.string()
            zone_type = r.s32()
            leds_min = r.u32()
            leds_max = r.u32()
            leds_count = r.u32()
            height = width = 0
            matrix_len = r.u16()
            if matrix_len:
                height = r.u32()
                width = r.u32()
                for _ in range(height * width):
                    r.u32()
            if self.protocol_version >= 4:
                # Per-zone segments; skipped, the controller does not use them.
                for _ in range(r.u16()):
                    r.string()
                    r.s32()
                    r.u32()
                    r.u32()
            zones.append(Zone(zone_name, zone_type, leds_min, leds_max,
                              leds_count, height, width))

        leds = []
        for _ in range(r.u16()):
            leds.append(r.string())
            r.u32()  # led value

        return Device(index=index, type=dev_type, name=name, vendor=vendor,
                      description=description, version=version, serial=serial,
                      location=location, active_mode=active_mode, modes=modes,
                      zones=zones, leds=leds)
