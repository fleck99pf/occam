# Device settings, recorded before removing Razer software

Read directly off the devices on 2026-07-25, while Synapse was still installed,
using `occam_probe`. This exists so nothing is lost if Razer software is gone and
a setting ever needs to be re-entered by hand.

Everything here was read from the hardware, not from a Synapse profile export.

## Identity

| Device | PID | Firmware | Serial |
|---|---|---|---|
| Leviathan V2 Pro | `0x0548` | v1.3 | *(redacted)* |
| Basilisk V3 | `0x0099` | v1.2 | *(redacted)* |

Serials are deliberately not recorded here now that this repository is public.
They identify specific physical units and some vendors treat one as informal
proof of ownership, and nothing in this project needs them. Read them back at
any time with `python -m occam_probe identify --pid <pid>`.
| Ornata V2 | `0x025D` | — | — |

The Ornata cannot be queried: Windows denies write access to its control
interface, so the probe cannot send it a command. See
[environment.md](environment.md).

Re-read any time with `python -m occam_probe identify --pid <pid>`.

## Basilisk V3 pointer settings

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

**Neither value is a default, and both are deliberate:**

- **1600 DPI** because 400 felt sluggish for day-to-day work.
- **500 Hz, deliberately not 1000 Hz.** This machine is used with
  [Parsec](https://parsec.app/), which does not filter or coalesce mouse input —
  a 1000 Hz mouse floods the network with input events during a remote session.
  500 Hz is a bandwidth compromise, not a performance concession.

Do not "restore" the polling rate to 1000 Hz on the assumption that higher is
better. It would regress remote sessions.

### Persistence status — not uniform

**DPI and DPI stages: confirmed persisted.** Reading with `varstore=0x01`, the
mouse's own flash, returns the same values as the live state.

**Polling rate: NOT confirmed.** Its command (`class=0x00 id=0x85`) takes no
varstore parameter, so there is no way to ask what is stored versus what is
merely active — the read above reflects the live value only. It is probably a
device-level setting held in flash, but that is an assumption.

Verify empirically after Razer software is removed and the machine has rebooted:

```
python -m occam_probe query --pid 0x0099 --class 0x00 --id 0x85 --args "00" --size 0x01 --tid 0x3F
```

A reply of `args=02` means 500 Hz survived. `args=01` means it reverted to
1000 Hz, in which case it needs setting again — and with Synapse gone that means
either temporarily reinstalling it or implementing the set command
(`class=0x00 id=0x0A`), which is otherwise out of scope.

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
