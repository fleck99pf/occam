"""Command line entry point for the Leviathan probe harness.

    python -m occam_probe enumerate          # list Razer HID collections
    python -m occam_probe enumerate --all    # every HID collection on the system
"""

from __future__ import annotations

import argparse
import sys

from . import analyze, sniff, winhid
from .device import (COMMON_TRANSACTION_IDS, RazerDevice, describe_candidates,
                     find_control_interfaces)
from .razer import RAZER_VID, STATUS_SUCCESS, RazerReport

# Devices we own (CLAUDE.md, "Hardware inventory"). Used only to label output.
# The Leviathan's LED frame, decoded in docs/razer-protocol.md.
LEVIATHAN_LED_CLASS = 0x0F
LEVIATHAN_LED_ID = 0x03
LEVIATHAN_LEDS_PER_ROW = 15

KNOWN_PIDS = {
    0x0548: "Leviathan V2 Pro (soundbar)",
    0x025D: "Ornata V2 (keyboard)",
    0x0099: "Basilisk V3 (mouse)",
}


def cmd_enumerate(args: argparse.Namespace) -> int:
    vid = None if args.all else args.vid
    pid = args.pid if not args.all else None

    interfaces = winhid.enumerate_interfaces(vendor_id=vid, product_id=pid)
    if not interfaces:
        print("No matching HID collections found.", file=sys.stderr)
        return 1

    interfaces.sort(key=lambda i: (
        i.product_id,
        -1 if i.interface_number is None else i.interface_number,
        -1 if i.collection is None else i.collection,
    ))

    current_pid = None
    for iface in interfaces:
        if iface.product_id != current_pid:
            current_pid = iface.product_id
            label = KNOWN_PIDS.get(iface.product_id, "")
            heading = f"{iface.vendor_id:04X}:{iface.product_id:04X}"
            if label:
                heading += f"  {label}"
            print(f"\n=== {heading} ===")

        marker = " <-- vendor-defined" if iface.is_vendor_defined else ""
        print(f"  {iface.describe()}{marker}")
        if iface.product:
            print(f"      product      : {iface.product}")
        if iface.manufacturer:
            print(f"      manufacturer : {iface.manufacturer}")
        if iface.open_error:
            print(f"      note         : no read/write handle (error {iface.open_error}); "
                  f"capabilities read via query-only handle")
        if iface.caps_error:
            print(f"      note         : HidP_GetCaps failed (0x{iface.caps_error:08X})")
        if args.paths:
            print(f"      path         : {iface.path}")

    print()
    return 0


def _select_interface(args: argparse.Namespace) -> tuple[str, int] | None:
    """Resolve --path/--pid to a (path, feature buffer size) pair, or None.

    The buffer size comes from the HID descriptor rather than a constant: the
    keyboard and mouse use 91-byte buffers, the Leviathan 65.
    """
    explicit = getattr(args, "path", None)
    if explicit:
        for iface in winhid.enumerate_interfaces(args.vid, args.pid):
            if iface.path.lower() == explicit.lower():
                if iface.feature_len < 2:
                    print(f"{explicit} exposes no feature report.", file=sys.stderr)
                    return None
                return explicit, iface.feature_len
        print(f"No HID collection matches --path {explicit}", file=sys.stderr)
        return None

    candidates = find_control_interfaces(args.vid, args.pid)
    if not candidates:
        print(f"No Razer control interface found for VID 0x{args.vid:04X}"
              + (f" PID 0x{args.pid:04X}" if args.pid is not None else ""),
              file=sys.stderr)
        print("Collections that do expose a feature report:", file=sys.stderr)
        print(describe_candidates(args.vid, args.pid), file=sys.stderr)
        if args.pid == 0x0548:
            print("\nThe Leviathan V2 Pro powers down and leaves the USB bus when "
                  "idle. Wake it (power button / play audio) and retry.",
                  file=sys.stderr)
        return None

    if len(candidates) > 1:
        print("Multiple control interfaces match; using the first. "
              "Pass --path to pick a specific one:", file=sys.stderr)
        for c in candidates:
            print(f"    {c}", file=sys.stderr)

    chosen = candidates[0]
    if chosen.interface.open_error:
        print(f"Warning: {chosen} could not be opened read/write earlier "
              f"(error {chosen.interface.open_error}); the write may fail.",
              file=sys.stderr)
    return chosen.path, chosen.buffer_size


def cmd_query(args: argparse.Namespace) -> int:
    selected = _select_interface(args)
    if selected is None:
        return 1
    path, buffer_size = selected

    arguments = bytes.fromhex(args.args.replace(",", " ")) if args.args else b""
    size = args.size if args.size is not None else len(arguments)

    tids = COMMON_TRANSACTION_IDS if args.tid is None else (args.tid,)
    print(f"path: {path}")
    print(f"frame size: {buffer_size - 1} bytes")
    print(f"request: class=0x{args.cmd_class:02X} id=0x{args.cmd_id:02X} "
          f"size={size} args={arguments.hex(' ') or '-'}")

    any_success = False
    for tid in tids:
        report = RazerReport(
            command_class=args.cmd_class,
            command_id=args.cmd_id,
            arguments=arguments,
            data_size=size,
            transaction_id=tid,
        )
        try:
            with RazerDevice(path, buffer_size, settle=args.settle) as dev:
                reply = dev.send(report)
        except OSError as exc:
            print(f"  tid=0x{tid:02X}  write/read failed: {exc.strerror or exc}")
            continue

        assert reply is not None
        echoed = (reply.command_class == args.cmd_class
                  and reply.command_id == args.cmd_id)
        flags = []
        if not reply.crc_ok:
            flags.append("bad-crc")
        if not echoed:
            flags.append("cmd-not-echoed")
        suffix = f"  [{', '.join(flags)}]" if flags else ""
        print(f"  tid=0x{tid:02X}  {reply.describe()}{suffix}")

        if reply.status == STATUS_SUCCESS and echoed and reply.crc_ok:
            any_success = True
            printable = bytes(reply.arguments).rstrip(b"\x00")
            if printable and all(32 <= b < 127 for b in printable):
                print(f"            as text: {printable.decode('ascii')!r}")

    return 0 if any_success else 2


def cmd_identify(args: argparse.Namespace) -> int:
    """Read firmware version and serial -- a read-only check that the stack works."""
    selected = _select_interface(args)
    if selected is None:
        return 1
    path, buffer_size = selected

    print(f"path: {path}")
    print(f"frame size: {buffer_size - 1} bytes\n")
    probes = (
        ("firmware version", 0x00, 0x81, 0x02),
        ("serial number", 0x00, 0x82, 0x16),
        ("device mode", 0x00, 0x84, 0x02),
    )

    working_tid = None
    for label, cls, cid, size in probes:
        tids = (working_tid,) if working_tid is not None else COMMON_TRANSACTION_IDS
        for tid in tids:
            report = RazerReport(command_class=cls, command_id=cid,
                                 data_size=size, transaction_id=tid)
            try:
                with RazerDevice(path, buffer_size, settle=args.settle) as dev:
                    reply = dev.send(report)
            except OSError:
                continue

            assert reply is not None
            if reply.status != STATUS_SUCCESS or not reply.crc_ok:
                continue
            if reply.command_class != cls or reply.command_id != cid:
                continue

            working_tid = tid
            data = bytes(reply.arguments)
            if cid == 0x81 and len(data) >= 2:
                value = f"v{data[0]}.{data[1]}"
            elif cid == 0x82:
                value = data.rstrip(b"\x00").decode("ascii", "replace")
            else:
                value = data.hex(" ")
            print(f"  {label:<18}: {value}   (transaction id 0x{tid:02X})")
            break
        else:
            print(f"  {label:<18}: no response")

    if working_tid is None:
        print("\nNo transaction id produced a valid reply. Either the device does not "
              "speak this protocol, or another process holds it exclusively.",
              file=sys.stderr)
        return 2
    return 0


def cmd_sniff(args: argparse.Namespace) -> int:
    selected = _select_interface(args)
    if selected is None:
        return 1
    path, buffer_size = selected

    print(f"path: {path}")
    print(f"frame size: {buffer_size - 1} bytes")
    print(f"polling {args.seconds:.1f}s every {args.interval * 1000:.0f}ms "
          f"(read-only; nothing is written to the device)\n")

    observations, stats = sniff.poll(
        path,
        buffer_size,
        duration=args.seconds,
        interval=args.interval,
        ignore_transaction_id=not args.keep_transaction_id,
        on_observation=lambda o: print(f"  {o.describe()}"),
    )

    print(f"\n{stats.describe()}")
    if args.out:
        sniff.write_jsonl(observations, args.out)
        print(f"written to {args.out}")
    return 0


def cmd_set_color(args: argparse.Namespace) -> int:
    """Drive the Leviathan directly: write a solid colour to every LED.

    Uses the frame layout decoded in docs/razer-protocol.md. This writes to the
    device, so Synapse must not be animating it -- setting a static effect in
    Synapse is enough, it goes quiet on its own.
    """
    selected = _select_interface(args)
    if selected is None:
        return 1
    path, buffer_size = selected

    try:
        rgb = bytes.fromhex(args.rgb)
    except ValueError:
        print(f"--rgb must be six hex digits, got {args.rgb!r}", file=sys.stderr)
        return 1
    if len(rgb) != 3:
        print(f"--rgb must be six hex digits (RRGGBB), got {args.rgb!r}",
              file=sys.stderr)
        return 1

    rows = [int(r) for r in args.rows.split(",")]
    print(f"path: {path}")
    print(f"writing R={rgb[0]:02x} G={rgb[1]:02x} B={rgb[2]:02x} "
          f"to {args.leds} LEDs on row(s) {rows}, transaction id 0x{args.tid:02X}\n")

    failures = 0
    with RazerDevice(path, buffer_size, settle=args.settle) as dev:
        for row in rows:
            frame_args = (bytes([0x00, 0x00, row, 0x00, args.leds - 1])
                          + rgb * args.leds)
            report = RazerReport(
                command_class=LEVIATHAN_LED_CLASS,
                command_id=LEVIATHAN_LED_ID,
                arguments=frame_args,
                data_size=len(frame_args),
                transaction_id=args.tid,
            )
            try:
                reply = dev.send(report)
            except OSError as exc:
                print(f"  row {row}: write failed: {exc.strerror or exc}")
                failures += 1
                continue

            assert reply is not None
            ok = reply.status == STATUS_SUCCESS and reply.crc_ok
            print(f"  row {row}: {reply.status_name}"
                  f"{'' if reply.crc_ok else ' [bad-crc]'}")
            if not ok:
                failures += 1

    return 1 if failures else 0


def cmd_analyze(args: argparse.Namespace) -> int:
    records = sniff.read_jsonl(args.capture)
    print(f"{args.capture}: {len(records)} record(s)\n")
    print(analyze.summarize(records, include_uninteresting=args.all_offsets))
    return 0


def cmd_diff(args: argparse.Namespace) -> int:
    records_a = sniff.read_jsonl(args.capture_a)
    records_b = sniff.read_jsonl(args.capture_b)
    label_a = args.label_a or args.capture_a
    label_b = args.label_b or args.capture_b
    print(f"{label_a}: {len(records_a)} record(s)")
    print(f"{label_b}: {len(records_b)} record(s)\n")
    print(analyze.compare(records_a, records_b, label_a, label_b))
    return 0


def build_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(
        prog="occam_probe",
        description="Probe harness for the Razer Leviathan V2 Pro RGB protocol.")
    sub = parser.add_subparsers(dest="command", required=True)

    p_enum = sub.add_parser(
        "enumerate", help="list HID top-level collections and their capabilities")
    p_enum.add_argument("--vid", type=lambda s: int(s, 0), default=RAZER_VID,
                        help="vendor id to filter on (default: 0x1532, Razer)")
    p_enum.add_argument("--pid", type=lambda s: int(s, 0), default=None,
                        help="product id to filter on (default: all Razer devices)")
    p_enum.add_argument("--all", action="store_true",
                        help="ignore VID/PID filters and list every HID collection")
    p_enum.add_argument("--paths", action="store_true",
                        help="also print the full device interface path")
    p_enum.set_defaults(func=cmd_enumerate)

    def add_target_args(p: argparse.ArgumentParser) -> None:
        p.add_argument("--vid", type=lambda s: int(s, 0), default=RAZER_VID,
                       help="vendor id (default: 0x1532, Razer)")
        p.add_argument("--pid", type=lambda s: int(s, 0), default=None,
                       help="product id; required when more than one Razer device "
                            "is attached")
        p.add_argument("--path", default=None,
                       help="exact HID interface path, overriding --vid/--pid")
        p.add_argument("--settle", type=float, default=0.03,
                       help="seconds to wait between the write and the read-back")

    p_id = sub.add_parser(
        "identify",
        help="read firmware version and serial (read-only stack check)")
    add_target_args(p_id)
    p_id.set_defaults(func=cmd_identify)

    p_query = sub.add_parser(
        "query", help="send one arbitrary Razer report and print the reply")
    add_target_args(p_query)
    p_query.add_argument("--class", dest="cmd_class", type=lambda s: int(s, 0),
                         required=True, help="command class byte, e.g. 0x0F")
    p_query.add_argument("--id", dest="cmd_id", type=lambda s: int(s, 0),
                         required=True, help="command id byte, e.g. 0x02")
    p_query.add_argument("--args", default="",
                         help="argument bytes as hex, e.g. '01 00 ff 00 00'")
    p_query.add_argument("--size", type=lambda s: int(s, 0), default=None,
                         help="data_size byte (default: length of --args)")
    p_query.add_argument("--tid", type=lambda s: int(s, 0), default=None,
                         help="transaction id (default: sweep the common ones)")
    p_query.set_defaults(func=cmd_query)

    p_sniff = sub.add_parser(
        "sniff",
        help="watch the frames Synapse sends to a device (read-only polling)")
    add_target_args(p_sniff)
    p_sniff.add_argument("--seconds", type=float, default=10.0,
                         help="how long to poll (default: 10)")
    p_sniff.add_argument("--interval", type=float, default=0.01,
                         help="seconds between polls (default: 0.01)")
    p_sniff.add_argument("--keep-transaction-id", action="store_true",
                         help="treat frames differing only by transaction id as "
                              "distinct (noisy; off by default)")
    p_sniff.add_argument("--out", default=None,
                         help="write observations to this .jsonl file for diffing")
    p_sniff.set_defaults(func=cmd_sniff)

    p_set = sub.add_parser(
        "set-color",
        help="drive the Leviathan: write a solid colour to every LED")
    add_target_args(p_set)
    p_set.add_argument("--rgb", required=True,
                       help="colour as six hex digits, e.g. ff0000 for red")
    p_set.add_argument("--rows", default="0,1",
                       help="comma-separated row indices (default: 0,1 -- both)")
    p_set.add_argument("--leds", type=int, default=LEVIATHAN_LEDS_PER_ROW,
                       help=f"LEDs per row (default: {LEVIATHAN_LEDS_PER_ROW})")
    p_set.add_argument("--tid", type=lambda s: int(s, 0), default=0x1F,
                       help="transaction id (default: 0x1F)")
    p_set.set_defaults(func=cmd_set_color)

    p_analyze = sub.add_parser(
        "analyze", help="report which byte offsets move within one capture")
    p_analyze.add_argument("capture", help="a .jsonl file written by `sniff --out`")
    p_analyze.add_argument("--all-offsets", action="store_true",
                           help="also include transaction id and crc, which always vary")
    p_analyze.set_defaults(func=cmd_analyze)

    p_diff = sub.add_parser(
        "diff",
        help="compare two captures taken in two lighting states to isolate "
             "the bytes that encode the difference")
    p_diff.add_argument("capture_a")
    p_diff.add_argument("capture_b")
    p_diff.add_argument("--label-a", default=None, help="name for the first capture")
    p_diff.add_argument("--label-b", default=None, help="name for the second capture")
    p_diff.set_defaults(func=cmd_diff)

    return parser


def main(argv: list[str] | None = None) -> int:
    parser = build_parser()
    args = parser.parse_args(argv)
    return args.func(args)


if __name__ == "__main__":
    raise SystemExit(main())
