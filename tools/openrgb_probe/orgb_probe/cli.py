"""Inspect the OpenRGB SDK server.

    python -m orgb_probe list           # devices, zones, LED counts
    python -m orgb_probe list --modes   # also every supported mode
"""

from __future__ import annotations

import argparse
import socket
import sys

from .client import DEFAULT_PORT, OpenRGBClient, ProtocolError

# The devices this project drives (CLAUDE.md, "Hardware inventory"). Matching is
# on a substring of the OpenRGB device name.
TARGETS = ("ornata", "basilisk")


def cmd_list(args: argparse.Namespace) -> int:
    try:
        client = OpenRGBClient(host=args.host, port=args.port)
    except (OSError, socket.timeout) as exc:
        print(f"Could not reach the OpenRGB SDK server at {args.host}:{args.port}: {exc}",
              file=sys.stderr)
        print("Is the OpenRGB service running with its SDK server enabled?",
              file=sys.stderr)
        return 1

    with client:
        print(f"server protocol version: {client.protocol_version}")
        try:
            devices = client.devices()
        except ProtocolError as exc:
            print(f"Failed to read the device list: {exc}", file=sys.stderr)
            return 1

        print(f"{len(devices)} device(s)\n")
        matched = []

        for dev in devices:
            is_target = any(t in dev.name.lower() for t in TARGETS)
            if is_target:
                matched.append(dev)
            marker = "  <-- target device" if is_target else ""
            print(f"[{dev.index}] {dev.name}{marker}")
            print(f"      type        : {dev.type_name}")
            if dev.vendor:
                print(f"      vendor      : {dev.vendor}")
            if dev.description and dev.description != dev.name:
                print(f"      description : {dev.description}")
            if dev.location:
                print(f"      location    : {dev.location}")
            print(f"      leds        : {dev.led_count}")

            for zone in dev.zones:
                shape = (f"{zone.matrix_height}x{zone.matrix_width} matrix"
                         if zone.is_matrix else zone.type_name)
                print(f"      zone        : {zone.name!r} "
                      f"[{shape}] {zone.leds_count} led(s)")

            active = (dev.modes[dev.active_mode].name
                      if 0 <= dev.active_mode < len(dev.modes) else "?")
            direct = "yes" if dev.has_direct_mode else "NO"
            print(f"      active mode : {active}")
            print(f"      direct mode : {direct}")

            if args.modes:
                print(f"      modes       : {', '.join(m.name for m in dev.modes)}")
            print()

        missing = [t for t in TARGETS
                   if not any(t in d.name.lower() for d in devices)]
        if missing:
            print(f"WARNING: no OpenRGB device matches: {', '.join(missing)}",
                  file=sys.stderr)
            print("Phase 2 drives the keyboard and mouse through OpenRGB, so both "
                  "must appear here.", file=sys.stderr)
            return 2

        no_direct = [d.name for d in matched if not d.has_direct_mode]
        if no_direct:
            print(f"WARNING: target device(s) without a Direct mode: "
                  f"{', '.join(no_direct)}", file=sys.stderr)
            print("Per-frame updates would otherwise be mode changes, which are "
                  "slow and may be persisted to device flash.", file=sys.stderr)
            return 2

    return 0


def build_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(
        prog="orgb_probe",
        description="Read-only inspection of the OpenRGB SDK server.")
    sub = parser.add_subparsers(dest="command", required=True)

    p_list = sub.add_parser("list", help="list devices, zones and LED counts")
    p_list.add_argument("--host", default="127.0.0.1")
    p_list.add_argument("--port", type=int, default=DEFAULT_PORT)
    p_list.add_argument("--modes", action="store_true",
                        help="also list every supported mode per device")
    p_list.set_defaults(func=cmd_list)

    return parser


def main(argv: list[str] | None = None) -> int:
    args = build_parser().parse_args(argv)
    return args.func(args)


if __name__ == "__main__":
    raise SystemExit(main())
