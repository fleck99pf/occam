"""Reduce captured frames down to the bytes that actually carry state.

Two questions matter when decoding an unknown protocol:

  summarize - within one capture, which byte offsets move at all? Constant bytes
      are structure (command routing, zone counts); moving bytes are payload.

  compare - across two captures taken in two known lighting states, which offsets
      take values in one state that they never take in the other? Those offsets
      are what encodes the difference, and everything else is noise.

Offsets are reported as indices into the 90-byte frame, so they line up with the
layout in razer.py rather than with the argument block alone.
"""

from __future__ import annotations

from dataclasses import dataclass, field

from .razer import HEADER_SIZE, TRAILER_SIZE

HEADER_NAMES = {
    0: "status",
    1: "transaction_id",
    2: "remaining_hi",
    3: "remaining_lo",
    4: "protocol_type",
    5: "data_size",
    6: "command_class",
    7: "command_id",
}


def field_name(offset: int, size: int) -> str:
    """Name an offset within a frame of `size` bytes.

    The trailer is anchored to the end of the frame, not to a fixed offset, so
    this has to know the size -- the Leviathan's CRC is at 62, the mouse's at 88.
    """
    if offset in HEADER_NAMES:
        return HEADER_NAMES[offset]
    if offset == size - 2:
        return "crc"
    if offset == size - 1:
        return "reserved"
    if HEADER_SIZE <= offset < size - TRAILER_SIZE:
        return f"arg[{offset - HEADER_SIZE}]"
    return f"byte[{offset}]"


def uninteresting_offsets(size: int) -> set[int]:
    """Offsets that change for reasons unrelated to lighting state.

    The transaction id increments per command and the CRC follows the payload,
    so both vary constantly and would otherwise bury the real signal.
    """
    return {1, size - 2}


@dataclass
class CommandGroup:
    """All frames sharing a command class/id."""

    command_class: int
    command_id: int
    frames: list[bytes] = field(default_factory=list)

    @property
    def key(self) -> tuple[int, int, int]:
        return (self.command_class, self.command_id, self.size)

    @property
    def label(self) -> str:
        return (f"class=0x{self.command_class:02X} id=0x{self.command_id:02X} "
                f"[{self.size}-byte frames]")

    @property
    def size(self) -> int:
        return len(self.frames[0]) if self.frames else 0

    def values_at(self, offset: int) -> set[int]:
        return {frame[offset] for frame in self.frames}

    def varying_offsets(self, include_uninteresting: bool = False) -> list[int]:
        skip = set() if include_uninteresting else uninteresting_offsets(self.size)
        return [off for off in range(self.size)
                if off not in skip and len(self.values_at(off)) > 1]


def group_frames(records: list[dict]) -> dict[tuple[int, int, int], CommandGroup]:
    """Bucket raw jsonl records by command class/id and frame size.

    Size is part of the key so a capture that somehow mixes frame sizes produces
    two clean groups rather than an index error partway through.
    """
    groups: dict[tuple[int, int, int], CommandGroup] = {}
    for rec in records:
        raw = bytes.fromhex(rec["raw"])
        if len(raw) < HEADER_SIZE + TRAILER_SIZE:
            continue
        key = (rec["command_class"], rec["command_id"], len(raw))
        group = groups.get(key)
        if group is None:
            group = CommandGroup(command_class=key[0], command_id=key[1])
            groups[key] = group
        group.frames.append(raw)
    return groups


def _format_values(values: set[int], limit: int = 8) -> str:
    ordered = sorted(values)
    shown = " ".join(f"{v:02x}" for v in ordered[:limit])
    if len(ordered) > limit:
        shown += f" ... ({len(ordered)} distinct)"
    return shown


def summarize(records: list[dict], include_uninteresting: bool = False) -> str:
    groups = group_frames(records)
    if not groups:
        return "No frames to analyze."

    lines = []
    for key in sorted(groups):
        group = groups[key]
        size = group.size
        lines.append(f"{group.label}   {len(group.frames)} frame(s)")

        varying = group.varying_offsets(include_uninteresting)
        arg_range = range(HEADER_SIZE, size - TRAILER_SIZE)

        if varying:
            lines.append("  varying:")
            for off in varying:
                lines.append(f"    {field_name(off, size):<12} @{off:<3} "
                             f"{_format_values(group.values_at(off))}")
        else:
            lines.append("  varying: none")

        nonzero_const = [
            off for off in arg_range
            if off not in varying
            and len(group.values_at(off)) == 1
            and next(iter(group.values_at(off))) != 0
        ]
        if nonzero_const:
            lines.append("  constant non-zero arguments:")
            for off in nonzero_const:
                value = next(iter(group.values_at(off)))
                lines.append(f"    {field_name(off, size):<12} @{off:<3} {value:02x}")
        lines.append("")

    return "\n".join(lines)


def compare(records_a: list[dict], records_b: list[dict],
            label_a: str = "A", label_b: str = "B") -> str:
    """Report offsets whose value sets differ between two captures."""
    groups_a = group_frames(records_a)
    groups_b = group_frames(records_b)

    shared = sorted(set(groups_a) & set(groups_b))
    only_a = sorted(set(groups_a) - set(groups_b))
    only_b = sorted(set(groups_b) - set(groups_a))

    lines = []
    for key in only_a:
        lines.append(f"only in {label_a}: {groups_a[key].label} "
                     f"({len(groups_a[key].frames)} frames)")
    for key in only_b:
        lines.append(f"only in {label_b}: {groups_b[key].label} "
                     f"({len(groups_b[key].frames)} frames)")
    if only_a or only_b:
        lines.append("")

    if not shared:
        lines.append("No command class/id appears in both captures.")
        return "\n".join(lines)

    for key in shared:
        ga, gb = groups_a[key], groups_b[key]
        size = ga.size
        lines.append(f"{ga.label}   {label_a}: {len(ga.frames)} frames, "
                     f"{label_b}: {len(gb.frames)} frames")

        skip = uninteresting_offsets(size)
        disjoint, overlapping = [], []
        for off in range(size):
            if off in skip:
                continue
            va, vb = ga.values_at(off), gb.values_at(off)
            if va == vb:
                continue
            (disjoint if not (va & vb) else overlapping).append((off, va, vb))

        if disjoint:
            lines.append("  distinguishing (value sets do not overlap) "
                         "-- most likely the state encoding:")
            for off, va, vb in disjoint:
                lines.append(f"    {field_name(off, size):<12} @{off:<3} "
                             f"{label_a}={_format_values(va)}  |  "
                             f"{label_b}={_format_values(vb)}")
        if overlapping:
            lines.append("  differing but overlapping (probably animation phase):")
            for off, va, vb in overlapping:
                lines.append(f"    {field_name(off, size):<12} @{off:<3} "
                             f"{label_a}={_format_values(va)}  |  "
                             f"{label_b}={_format_values(vb)}")
        if not disjoint and not overlapping:
            lines.append("  identical across both captures.")
        lines.append("")

    return "\n".join(lines)
