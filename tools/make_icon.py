"""Generate assets/occam.ico -- the aperture-ring mark.

Dependency-free on purpose, like the rest of the tooling: an .ico is a small
header plus bottom-up BGRA bitmaps, so there is no reason to pull in Pillow for
a build-time asset that changes once a year.

The mark is a ring with an RGB arc sweeping around it. At tray sizes the ring
survives where interior detail would not, which is why the design puts all the
information in the silhouette and the hue rather than in shapes inside it.

Run:  python tools/make_icon.py
"""

from __future__ import annotations

import math
import struct
from pathlib import Path

# Rendered at this multiple then box-filtered down, which is how the curve gets
# smooth edges without any antialiasing machinery.
SUPERSAMPLE = 8

SIZES = (16, 24, 32, 48, 64, 128, 256)

OUTPUT = Path(__file__).resolve().parent.parent / "assets" / "occam.ico"


def hsv_to_rgb(h: float, s: float, v: float) -> tuple[float, float, float]:
    h -= math.floor(h)
    i = int(h * 6.0) % 6
    f = h * 6.0 - math.floor(h * 6.0)
    p = v * (1.0 - s)
    q = v * (1.0 - s * f)
    t = v * (1.0 - s * (1.0 - f))
    return ((v, t, p), (q, v, p), (p, v, t),
            (p, q, v), (t, p, v), (v, p, q))[i]


def render(size: int) -> bytes:
    """Render one square image as bottom-up BGRA rows."""
    hi = size * SUPERSAMPLE
    centre = (hi - 1) / 2.0

    # Proportions chosen so the ring stays readable at 16px: much thinner and
    # it disappears, much thicker and it stops looking like a ring.
    outer = hi * 0.46
    inner = hi * 0.27

    # The gap sits at the lower left, which keeps the mark from reading as a
    # plain circle and gives the sweep somewhere to start and end.
    gap_centre = math.radians(215.0)
    gap_half = math.radians(34.0)

    accum = [[0.0, 0.0, 0.0, 0.0] for _ in range(size * size)]

    for sy in range(hi):
        dy = sy - centre
        for sx in range(hi):
            dx = sx - centre
            radius = math.hypot(dx, dy)
            if radius < inner or radius > outer:
                continue

            angle = math.atan2(dy, dx) % (2.0 * math.pi)
            delta = abs((angle - gap_centre + math.pi) % (2.0 * math.pi) - math.pi)
            if delta < gap_half:
                continue

            # Hue sweeps around the ring so the mark carries the RGB idea
            # without needing three separate coloured shapes.
            hue = (angle / (2.0 * math.pi) + 0.55) % 1.0
            r, g, b = hsv_to_rgb(hue, 0.85, 1.0)

            # Slight inward falloff, so the ring reads as lit rather than flat.
            mid = (inner + outer) * 0.5
            edge = 1.0 - abs(radius - mid) / ((outer - inner) * 0.5)
            glow = 0.55 + 0.45 * max(0.0, edge)

            px = accum[(sy // SUPERSAMPLE) * size + (sx // SUPERSAMPLE)]
            px[0] += b * glow
            px[1] += g * glow
            px[2] += r * glow
            px[3] += 1.0

    samples = float(SUPERSAMPLE * SUPERSAMPLE)
    rows: list[bytes] = []
    for y in range(size):
        row = bytearray()
        for x in range(size):
            b, g, r, a = accum[y * size + x]
            alpha = a / samples
            if alpha <= 0.0:
                row += b"\x00\x00\x00\x00"
                continue
            # Colour is the average over covered subsamples only, so edge
            # pixels keep their hue instead of being darkened toward black.
            row += bytes((
                min(255, round(b / a * 255.0)),
                min(255, round(g / a * 255.0)),
                min(255, round(r / a * 255.0)),
                min(255, round(alpha * 255.0)),
            ))
        rows.append(bytes(row))

    return b"".join(reversed(rows))  # .ico bitmaps are bottom-up


def build_image(size: int) -> bytes:
    pixels = render(size)

    header = struct.pack(
        "<IiiHHIIiiII",
        40,          # header size
        size,
        size * 2,    # height counts the XOR bitmap plus the AND mask
        1,           # planes
        32,          # bits per pixel
        0,           # BI_RGB
        len(pixels),
        0, 0, 0, 0)

    # A 32-bit icon carries its own alpha, but the AND mask must still be
    # present and correctly padded. All zero means "use the alpha channel".
    mask_stride = ((size + 31) // 32) * 4
    mask = b"\x00" * (mask_stride * size)

    return header + pixels + mask


def main() -> None:
    images = [(size, build_image(size)) for size in SIZES]

    directory = struct.pack("<HHH", 0, 1, len(images))
    offset = len(directory) + 16 * len(images)

    entries = b""
    for size, data in images:
        entries += struct.pack(
            "<BBBBHHII",
            0 if size >= 256 else size,   # 0 means 256 in the .ico format
            0 if size >= 256 else size,
            0, 0, 1, 32,
            len(data), offset)
        offset += len(data)

    OUTPUT.parent.mkdir(parents=True, exist_ok=True)
    OUTPUT.write_bytes(directory + entries + b"".join(d for _, d in images))
    print(f"wrote {OUTPUT} ({OUTPUT.stat().st_size} bytes, "
          f"{len(images)} sizes: {', '.join(str(s) for s, _ in images)})")


if __name__ == "__main__":
    main()
