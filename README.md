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
```

`sniff` is read-only: it polls the device's feature report to observe what
Synapse is writing, and never writes anything itself. `query` does write, so
stop Synapse's Chroma effects before using it — otherwise the two fight over the
same buffer. See [docs/razer-protocol.md](docs/razer-protocol.md) for why, and
for the full decoding procedure.

## Status

- **Phase 0 — scaffolding:** done, apart from installing OpenRGB and confirming
  it drives the keyboard and mouse. That is the next prerequisite.
- **Phase 1 — Leviathan probe:** harness built and validated against live Synapse
  traffic. The Leviathan itself is not yet decoded — it powers off and leaves the
  USB bus when idle, and was unavailable during the session that built the tools.
- **Phases 2-5:** not started.

Findings so far are in [docs/environment.md](docs/environment.md) and
[docs/razer-protocol.md](docs/razer-protocol.md).
