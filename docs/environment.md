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
| OpenRGB | installed as an **Automatic Windows service** running as `LocalSystem`, `C:\Program Files\OpenRGB\OpenRGB.exe`; SDK server listening on `6742` |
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

### State after removing Razer software

Synapse, Chroma, Cortex and Axon were uninstalled on 2026-07-25. Verified after
a reboot:

| Check | Result |
|---|---|
| Razer services / processes | none |
| Basilisk polling rate | **500 Hz, survived** |
| Basilisk DPI + stages | 1600, five stages, survived |
| Device mode | reset itself to `0x00` (normal) — no action needed |
| Writes to the Leviathan | zero; the device is exclusively ours |
| OpenRGB | unaffected: protocol 4, all four devices, both targets in Direct |
| Ornata control interface | **still `ERROR_ACCESS_DENIED`** |

The polling rate was the one setting genuinely at risk, since its command exposes
no way to check what is stored versus merely active. It persisted.

Three inert PnP nodes remain registered (`RZCONTROL` x2, `RZVIRTUAL` x1) with no
services or drivers behind them. Harmless; not worth hand-removing.

### Access denied on the keyboard, and why OpenRGB gets around it

Windows refuses write access to HID collections it treats as the system keyboard
or mouse. That is why the Ornata's control interface cannot be opened read/write
by an ordinary process, and why the probe harness cannot be pointed at it.

OpenRGB drives that *same* interface — its reported location for the Ornata is
`HID#VID_1532&PID_025D&MI_02`, byte for byte the collection that denied us
access. The difference is that the OpenRGB service runs as `LocalSystem`.

This is a load-bearing detail for Phase 2: the controller runs as a normal
logon-time Scheduled Task in the user's session, so it **cannot** fall back to
direct HID for the keyboard. Going through OpenRGB is not a convenience there,
it is the only option short of running our own process elevated.

Confirmed after Razer software was fully uninstalled: the interface is *still*
access-denied. The restriction is Windows refusing write access to the system
keyboard, not a Razer filter driver that removal would have cleared. Nobody
should spend time looking for a direct-HID shortcut to the Ornata — there isn't
one at user privilege.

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

## OpenRGB

Server protocol version **4**. Enumerated with `python -m orgb_probe list`.

| # | Device | Type | LEDs | Zones | Direct mode |
|---|---|---|---|---|---|
| 0 | Dell G Series LED Controller | keyboard | **0** | none | no |
| 1 | Razer Ornata Chroma V2 | keyboard | 132 | `Keyboard` 6x22 matrix | yes |
| 2 | Alienware AW3423DWF | monitor | 3 | `Logo`, `Number`, `Power Button` | yes |
| 3 | Razer Basilisk V3 | mouse | 11 | `Logo`, `Scroll Wheel`, `LED Strip` (9, linear) | yes |

Both target devices are present and both expose **Direct** mode, which is the
mode an external animation engine needs — without it every frame would be a mode
change, too slow for a tick loop and liable to be persisted to device flash.

The Ornata's 6x22 matrix is a genuine per-key addressable grid, so the reactive
ripple effect described in CLAUDE.md is achievable as literally specified. The
Basilisk's 11 LEDs are three zones, so its reactive cue would have to be a
flash/pulse — which is why it defaults to `ambient` only.

### The two non-Razer devices

Neither is part of the plan; recorded so they are not rediscovered later.

- **Dell G Series LED Controller** (`VID_187C&PID_0550`) — almost certainly the
  Alienware desktop's internal lighting. OpenRGB reports **zero LEDs** and no
  Direct mode, so there is nothing addressable to drive. Nothing to decide here.
- **Alienware AW3423DWF** (`VID_187C&PID_100E`) — the monitor's three accent
  LEDs, with Direct mode. Technically drivable. If it is ever added, it should
  **not** share the 30-60fps ambient tick: monitor lighting over HID is typically
  rate-limited, and pushing frames at that rate risks lag or flicker. It would
  need per-device update-rate limiting, which the engine does not have yet.

Because effect participation is config-driven, adding either later costs a config
entry rather than a rebuild. Neither is worth designing around now.

### SDK server exposure

OpenRGB's SDK server binds `0.0.0.0:6742` by default — all interfaces, no
authentication. Windows' default-deny inbound firewall means that is normally
not reachable from the LAN, but the exposure would begin the moment an allow
rule appears, whether added deliberately or by an installer.

Binding it to loopback closes that off regardless: add `--server-host 127.0.0.1`
to the service's binary path. Nothing in this project needs it reachable
off-box, so that is worth doing on any machine running it.

Note also that the service runs as `LocalSystem` and therefore reads
`LocalSystem`'s profile, not the user's. `%APPDATA%\OpenRGB\OpenRGB.json` belongs
to the GUI run interactively and contains no `Server` section — so the service is
running on defaults, and **settings changed in the GUI will not necessarily apply
to the service**. Worth remembering before concluding a setting "did not work".

## Open questions from CLAUDE.md

**Does the Leviathan expose RGB over the audio interface or a separate one?**
Separate. The device is a USB composite with `MI_00` (SFU/firmware update),
`MI_01` (MEDIA — the actual audio function), `MI_04` (a plain HID collection),
and `MI_05`, which splits into `COL01` (vendor-defined usage page) and `COL02`
(consumer control). Lighting control will be on `MI_05 COL01`; the vendor-defined
usage page is where Razer control traffic always lives. Capability details for
that collection still need to be read back while the device is awake.

**Can OpenRGB run headless / as a boot service?** Yes — answered. It is installed
and running exactly that way (Automatic service, `LocalSystem`), with the SDK
server up and both target devices claimed. We do not need to manage its process
lifecycle; treat it as an ordinary service dependency.

**OpenRGB SDK protocol version to pin against?** Version **4**, which is what the
installed server negotiates. The C++ client should request 4 and refuse to run
against a server offering less rather than silently degrading: the layout of the
controller-data blob changes between versions, so a mismatched parser reads
garbage instead of failing cleanly.
