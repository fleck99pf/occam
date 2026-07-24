# Environment findings

Recorded 2026-07-24 on the development machine. Re-run `python -m occam_probe enumerate`
after any hardware change rather than trusting this file blindly.

## Toolchain

| Tool | Status |
|---|---|
| Visual Studio Community 2026 (18.2.1) | installed, `C:\Program Files\Microsoft Visual Studio\18\Community` |
| MSVC toolset | 14.50.35717 (cl 19.50.35723) |
| CMake | 3.x bundled with VS — no standalone install needed |
| Ninja | bundled with VS |
| Windows SDK | 10.0.19041 / 22000 / 22621 / 26100 |
| Python | 3.14.4 |
| Git | installed |
| OpenRGB | **not installed** — Phase 0 prerequisite, still outstanding |
| Wireshark / USBPcap | **not installed** — and, per the findings below, probably not needed |

`scripts\build.cmd` locates VS via `vswhere`, runs `vcvars64.bat`, and puts the
VS-bundled CMake and Ninja on `PATH`, so a plain shell can build without the IDE.

Two Windows quirks worth knowing, both already handled in that script:

- `vcvars64.bat` prints `'vswhere.exe' is not recognized` to stderr on this machine
  and still succeeds. The error comes from Microsoft's own script, not ours.
- The current directory is not on the executable search path here, so a bare
  `vswhere.exe` inside `for /f` fails. The script uses an explicit `.\` prefix.

## Devices

All three target devices are Razer, vendor id `0x1532`.

| Device | PID | Control interface | Notes |
|---|---|---|---|
| Basilisk V3 (mouse) | `0x0099` | `MI_03`, feature report 91 bytes | opens read/write cleanly |
| Ornata V2 (keyboard) | `0x025D` | `MI_02`, feature report 91 bytes | `CreateFile` for write returns `ERROR_ACCESS_DENIED` (5) |
| Leviathan V2 Pro (soundbar) | `0x0548` | `MI_05` `COL01`, vendor-defined | **not testable yet — see below** |

A 91-byte feature report is the signature of a Razer control interface: the
90-byte Razer frame plus the leading HID report-id byte. Nothing else on these
devices uses that size, which is what `find_control_interfaces()` keys on.

### Access denied on the keyboard

Windows refuses write access to HID collections it treats as the system keyboard
or mouse. That is why the Ornata's control interface cannot be opened read/write
by an ordinary process. This does not block the plan — the keyboard is driven
through OpenRGB, which deals with this itself — but it does mean the probe
harness cannot be pointed at the Ornata.

### The Leviathan leaves the USB bus

The soundbar was present at the start of the session and had **completely
disappeared** from USB roughly twenty minutes later: no HID collections, no USB
composite device, and its audio endpoint gone from the system as well. It came
back only after being woken.

This contradicts the assumption in CLAUDE.md that the Leviathan is effectively
always connected because it is not on the KVM. In practice it powers down when
idle, so it needs the same hotplug treatment as the KVM-switched devices — and
it will be unavailable for probing unless it is deliberately kept awake.

**Practical consequence for Phase 1:** wake the soundbar and keep audio playing
through it for the duration of a capture session.

### Ornata LampArray interface

The Ornata V2 also exposes `MI_03 COL01` on usage page `0x59` (Lighting And
Illumination) with a 64-byte feature report — a HID LampArray endpoint, the
interface behind Windows Dynamic Lighting. Not used by this project, but it is a
standards-based lighting path that exists independently of both Razer and
OpenRGB, and may be worth revisiting if the OpenRGB dependency ever becomes
annoying.

## Open questions from CLAUDE.md

**Does the Leviathan expose RGB over the audio interface or a separate one?**
Separate. The device is a USB composite with `MI_00` (SFU/firmware update),
`MI_01` (MEDIA — the actual audio function), `MI_04` (a plain HID collection),
and `MI_05`, which splits into `COL01` (vendor-defined usage page) and `COL02`
(consumer control). Lighting control will be on `MI_05 COL01`; the vendor-defined
usage page is where Razer control traffic always lives. Capability details for
that collection still need to be read back while the device is awake.

**Can OpenRGB run headless / as a boot service?** Not yet investigated —
OpenRGB is not installed. Still open.

**OpenRGB SDK protocol version to pin against?** Still open, blocked on the same.
