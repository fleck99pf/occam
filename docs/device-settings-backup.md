# Device settings, recorded before removing Razer software

Read directly off the devices on 2026-07-25, while Synapse was still installed,
using `occam_probe`. This exists so nothing is lost if Razer software is gone and
a setting ever needs to be re-entered by hand.

Everything here was read from the hardware, not from a Synapse profile export.

## Identity

| Device | PID | Firmware | Serial |
|---|---|---|---|
| Leviathan V2 Pro | `0x0548` | v1.3 | `562350B03200073` |
| Basilisk V3 | `0x0099` | v1.2 | `632517H21315375` |
| Ornata V2 | `0x025D` | — | — |

The Ornata cannot be queried: Windows denies write access to its control
interface, so the probe cannot send it a command. See
[environment.md](environment.md).

Re-read any time with `python -m occam_probe identify --pid <pid>`.

## Basilisk V3 pointer settings

Confirmed **persisted to the device** — reading with `varstore=0x01`, which is
the mouse's own flash, returns the same values as the live state. These survive
uninstalling every piece of Razer software.

```
current DPI    : 1600 x 1600
polling rate   : 500 Hz
DPI stages     : 5 configured, currently on stage 3
    stage 1:  400 x  400
    stage 2:  800 x  800
    stage 3: 1600 x 1600   <-- active
    stage 4: 3200 x 3200
    stage 5: 6400 x 6400
```

Note 500 Hz is not the factory default, so it was a deliberate choice worth
keeping.

Onboard profile slots are labelled by colour in Synapse; these were saved to the
**red** slot. The colour is only a slot label — the mouse's profile indicator
shows which one is active.

### How these were read

`class=0x04 id=0x85` returns DPI as `[varstore, dpi_x_hi, dpi_x_lo, dpi_y_hi,
dpi_y_lo, ...]`, and `class=0x04 id=0x86` returns the stage table as `[varstore,
active_index, count, then 7 bytes per stage: index, x_hi, x_lo, y_hi, y_lo, 0,
0]`. Polling rate is `class=0x00 id=0x85`, one byte, where `1`=1000 Hz,
`2`=500 Hz, `4`=250 Hz, `8`=125 Hz. Pass `varstore=0x00` to read the live value
and `0x01` to read what is stored in the device.

Request enough argument bytes to hold the whole reply — asking for 26 bytes of
the stage table silently truncates it mid-stage.

## Device mode

Both queryable devices report **device mode `0x03` (driver mode)**, set by
Synapse. Uninstalling Synapse does not reset it.

This is not expected to cause problems — the devices still enumerate and work as
ordinary HID peripherals — but if the mouse ignores its onboard DPI stages after
Razer software is removed, this is the first thing to suspect. Setting it back to
normal mode is a single command, `class=0x00 id=0x04` with argument `0x00`.
Reading it back is `class=0x00 id=0x84`.

## Out of scope

occam does not manage DPI, polling rate, button mapping, or macros — those are
explicit non-goals in [CLAUDE.md](../CLAUDE.md). Onboard memory is what preserves
them, which is why the settings above were pushed to the device before Razer
software was removed. If they ever need changing again, the options are the
device's own DPI-stage button or temporarily reinstalling Synapse.
