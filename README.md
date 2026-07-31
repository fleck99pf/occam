# occam

A replacement for Razer Synapse: a lightweight, always-on Windows app that drives
RGB lighting and animations for a fixed set of personal peripherals — a Razer
Ornata V2 keyboard, a Basilisk V3 mouse, and a Leviathan V2 Pro soundbar.

Scope, architecture, and the phase plan live in [CLAUDE.md](CLAUDE.md). This file
is just how to build and run things.

## Layout

```
src/app/                     the always-on controller (C++)
tools/leviathan_probe/       dev-time USB/HID probe harness (Python)
tools/openrgb_probe/         dev-time OpenRGB SDK inspector (Python)
docs/                        environment and protocol findings
scripts/build.cmd            configure + build without opening the IDE
```

## Building the controller

Open the folder in Visual Studio 2026 — it reads `CMakePresets.json` directly —
or from any shell:

```
scripts\build.cmd            # Debug
scripts\build.cmd Release
```

The script finds Visual Studio itself and uses the CMake and Ninja that ship with
it, so no standalone CMake install is required. Binaries land in
`build\msvc-x64\bin\<Config>\`.

Requires the Visual Studio C++ workload; the build is Windows-only by design.

## The probe harness

A dev-time tool for reverse-engineering the Leviathan's lighting protocol. Pure
`ctypes` against the Windows HID API — no pip install, no admin rights.

```
cd tools\leviathan_probe

python -m occam_probe enumerate                       # Razer HID collections and capabilities
python -m occam_probe identify   --pid 0x0099         # firmware/serial, read-only
python -m occam_probe sniff      --pid 0x0099 --seconds 10 --out a.jsonl
python -m occam_probe analyze    a.jsonl              # which bytes move
python -m occam_probe diff       a.jsonl b.jsonl      # which bytes encode the difference
python -m occam_probe query      --pid 0x0099 --class 0x0F --id 0x03 --args "00 ff"
python -m occam_probe set-color  --pid 0x0548 --rgb ff0000   # drive the soundbar
```

`enumerate`, `sniff` and `analyze` are read-only. `sniff` polls the device's
feature report to observe what Synapse is writing and never writes itself; it
reports observed write count and interval alongside distinct payloads, because a
device refreshed with unchanging content looks idle if you only count the latter.

`query` and `set-color` do write. Synapse must be stopped first — a static effect
is not enough, it reasserts every five seconds regardless. See
[docs/razer-protocol.md](docs/razer-protocol.md) for the frame layout and the
full decoding procedure.

## The OpenRGB inspector

Read-only. Confirms which devices the SDK server claims and which protocol
version to build the C++ client against.

```
cd tools\openrgb_probe
python -m orgb_probe list
python -m orgb_probe list --modes
```

It exits non-zero if either target device is missing or lacks a Direct mode, so
it doubles as a pre-flight check for Phase 2.

## Tests

```
build\msvc-x64\bin\Release\occam_tests.exe   # pure logic, no hardware
occam selftest                                 # every device dark on Off
occam keytest                                  # keypress mapping + participation
occam hotplugtest                              # drop each device, confirm recovery
```

The hardware-dependent three matter more -- every serious bug in this project has
been an integration bug -- but `occam_tests` covers the JSON reader, config
parsing and canvas geometry, and caught a real off-by-one in `Canvas::average` on
its first run.

## Installing

Requires an elevated prompt:

```
scripts\build.cmd Release
powershell -ExecutionPolicy Bypass -File scripts\install.ps1
```

That copies the binary to `%PROGRAMFILES%\occam`, seeds a config at
`%PROGRAMDATA%\occam\config.json` if none exists, and registers a Scheduled Task
that starts it at logon **with highest privileges**.

The elevation is load-bearing rather than cosmetic: recovering the keyboard and
mouse after a KVM switch or a resume from sleep requires restarting the OpenRGB
service, and a Scheduled Task grants the rights to do that at logon without a UAC
prompt. Run unelevated and occam still works, but reports
`OpenRGB service restart on hotplug: UNAVAILABLE` and cannot recover those two
devices when OpenRGB loses them.

```
schtasks /end /tn occam      # stop
schtasks /run /tn occam      # start
powershell -ExecutionPolicy Bypass -File scripts\uninstall.ps1
```

Uninstall keeps config and saved state unless given `-Purge`.

## Status

- **Phase 0 — scaffolding:** done. OpenRGB is installed as a service and confirmed
  driving the keyboard and mouse, both in Direct mode.
- **Phase 1 — Leviathan probe: done.** The soundbar's LED protocol is decoded and
  we can drive it — it speaks the Razer protocol at a 64-byte frame size on
  `MI_04`, two rows of 15 RGB LEDs. Confirmed by writing a colour and watching
  the device change. Note it powers off and leaves the USB bus when idle, so it
  must be awake to work on.
- **Phase 2 — controller core: done.** Eleven profiles, tray with profile switching
  and persistence, keypress reactivity via Raw Input, a measured 60 Hz with a
  genuinely idle static path (0.00% of a core on Off).
- **Phase 3 — hotplug: done.** Reconnect backoff, `WM_DEVICECHANGE`,
  sleep/resume recovery, and an OpenRGB service restart for the one failure mode
  that cannot be fixed from our side — see below.
- **Phase 4 — packaging: done.** See Installing above.
- **Phase 5 — cancelled.** Game takeover is out of scope.

Razer software is fully uninstalled. Its settings survive on the devices
themselves; see [docs/device-settings-backup.md](docs/device-settings-backup.md).

### Why the elevation is necessary

OpenRGB opens device handles when it first detects hardware and never
re-detects. After a KVM switch or a resume it still lists the keyboard at the
same index and location, accepts writes, and lights nothing — and a stale
controller is indistinguishable from a healthy one through its SDK, so this can
be pre-empted but never detected. Restarting the service is the only reliable
recovery, which is why the Scheduled Task runs elevated.

Do not attempt to fix it with `REQUEST_RESCAN_DEVICES`: that packet kills the
service outright.

Findings so far are in [docs/environment.md](docs/environment.md) and
[docs/razer-protocol.md](docs/razer-protocol.md).

## License

MIT — see [LICENSE](LICENSE).

The Razer wire format this depends on is also documented by the GPL-2.0
[openrazer](https://openrazer.github.io/) project. No code was taken from it;
see the Provenance section of [docs/razer-protocol.md](docs/razer-protocol.md)
for a precise account of what that means.
