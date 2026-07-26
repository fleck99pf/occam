"""Is the keyboard dark because of OpenRGB, or because of us?

Run this while the keyboard is stuck dark after a KVM switch. It stops the occam
tray app so nothing competes for the devices, then paints the keyboard directly
through OpenRGB and tells you what the result means.

    python tools\\kvm_probe.py

Safe: it only sets colours. It deliberately sends no rescan or other control
command -- an earlier attempt at REQUEST_RESCAN_DEVICES crashed the OpenRGB
service outright.
"""

from __future__ import annotations

import struct
import subprocess
import sys
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent / "openrgb_probe"))
from orgb_probe.client import OpenRGBClient  # noqa: E402

TARGET = "Ornata"
PKT_UPDATE_LEDS = 1050
PKT_SET_CUSTOM_MODE = 1100


def stop_occam() -> None:
    """Our own app writes at 60fps and would overwrite anything we paint."""
    result = subprocess.run(
        ["taskkill", "/IM", "occam.exe", "/F"],
        capture_output=True, text=True)
    if result.returncode == 0:
        print("stopped the occam tray app so it cannot overwrite this test")
    else:
        print("occam was not running")


def paint(client: OpenRGBClient, device, rgb: tuple[int, int, int]) -> None:
    client._send(PKT_SET_CUSTOM_MODE, b"", device=device.index)
    count = device.led_count
    packed = rgb[0] | (rgb[1] << 8) | (rgb[2] << 16)
    payload = struct.pack("<IH", 4 + 2 + count * 4, count)
    payload += struct.pack("<I", packed) * count
    client._send(PKT_UPDATE_LEDS, payload, device=device.index)


def main() -> int:
    stop_occam()
    time.sleep(1.0)

    try:
        client = OpenRGBClient()
    except OSError as exc:
        print(f"\nCannot reach OpenRGB: {exc}")
        print("If the service is stopped, start it from an admin prompt:")
        print("    Start-Service OpenRGB")
        return 1

    with client:
        keyboard = next((d for d in client.devices() if TARGET in d.name), None)
        if keyboard is None:
            print(f"\nOpenRGB does not list a device matching '{TARGET}'.")
            print("RESULT: OpenRGB has lost the keyboard entirely. The problem is")
            print("        below us -- nothing occam does can reach it.")
            return 2

        print(f"\nOpenRGB lists: {keyboard.name}")
        print(f"  index {keyboard.index}, {keyboard.led_count} LEDs")
        print(f"  location {keyboard.location}")

        print("\nPainting the keyboard, three seconds each. WATCH IT:")
        for name, rgb in (("MAGENTA", (255, 0, 255)),
                          ("GREEN", (0, 255, 0)),
                          ("BLUE", (0, 0, 255))):
            paint(client, keyboard, rgb)
            print(f"  -> {name}")
            time.sleep(3.0)

    print("\n" + "=" * 66)
    print("If the keyboard DID change colour:")
    print("  OpenRGB can still drive it, so the bug is in occam. Say so and")
    print("  the search narrows to our reconnect path.")
    print()
    print("If the keyboard stayed DARK:")
    print("  OpenRGB itself cannot reach the keyboard any more, even though it")
    print("  still lists it. Nothing occam does can fix that; the service has")
    print("  to be restarted after a KVM switch. Say so and we design around it.")
    print("=" * 66)
    print("\nRestart occam when you are done:")
    print("    build\\msvc-x64\\bin\\Release\\occam.exe")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
