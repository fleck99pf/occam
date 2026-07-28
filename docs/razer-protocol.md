# The Razer control protocol, as observed here

## Provenance

Worth being precise about, since this repository is MIT-licensed and
[openrazer](https://openrazer.github.io/) — which documents the same frame
format — is GPL-2.0.

**No openrazer source code was copied, adapted, or consulted line by line.** The
implementations — `tools/leviathan_probe/occam_probe/razer.py` and
`src/core/leviathan_device.cpp` — were written against the byte layout described
below, and every claim in this document was independently confirmed against
traffic captured from real hardware: see the CRC verification and the worked
examples further down.

What openrazer contributes is *prior public documentation of the same facts*. The
90-byte frame layout is a description of how a piece of hardware behaves: a
sequence of bytes on a wire, and an XOR over a range of them. It is credited here
because that is honest and useful to a reader, not because anything was taken
from it.

This is **not** a clean-room reimplementation, and is not claimed as one: no
separation was maintained between someone reading the prior documentation and
someone writing the code. The claim is narrower and checkable — the layout is a
factual interface description, it was verified here rather than assumed, and no
GPL-licensed source was used.

**The parts that matter most are original in any case.** openrazer has no support
for the Leviathan V2 Pro. Its 64-byte frame size, its control interface being
`MI_04` rather than the vendor-defined collection, the LED frame's row and column
header, and the 15-triple colour block were all decoded here from captured
traffic, and are documented publicly in this file for the first time as far as I
know.

If any of the above is wrong, or an openrazer maintainer disagrees with this
characterisation, please open an issue — I would rather correct it than argue it.


## Frame layout

Razer peripherals take commands as HID **feature reports**, written with
`HidD_SetFeature` and read back with `HidD_GetFeature`. On Windows the buffer
carries a leading report-id byte (`0x00`) followed by the frame itself.

**The frame size is not the same on every device.** The keyboard and mouse use
90 bytes; the Leviathan V2 Pro uses 64. The field layout is identical, anchored
to both ends of the frame — header at the front, CRC and reserved byte in the
last two positions.

| Offset | Field |
|---|---|
| 0 | status |
| 1 | transaction id |
| 2..3 | remaining packets (big endian) |
| 4 | protocol type |
| 5 | data size |
| 6 | command class |
| 7 | command id |
| 8 .. size-3 | arguments |
| size-2 | CRC |
| size-1 | reserved |

So the argument block is 80 bytes on a 90-byte device and 54 on the Leviathan,
and the CRC sits at offset 88 or 62 respectively.

The CRC is an XOR of bytes 2 through `size-3` inclusive — it deliberately
excludes the status and transaction-id bytes at the front and the CRC and
reserved bytes at the back.

Assuming a fixed 90 is what initially made the Leviathan look as though it spoke
some other protocol: the harness keyed on a 91-byte feature buffer, found none,
and reported no control interface at all.

Status values: `0x00` new command, `0x01` busy, `0x02` success, `0x03` failure,
`0x04` timeout, `0x05` not supported.

The same layout is documented by [openrazer](https://openrazer.github.io/)
(GPL-2.0); see Provenance at the top of this file for exactly what that does and
does not mean here.

**This layout is confirmed, not assumed.** Frames captured live from Razer
Synapse parse cleanly against it, and every one of them passes the CRC check
above.

## Reading traffic without a capture driver

The intended Phase 1 approach was USBPcap plus Wireshark. That turned out to be
unnecessary.

A Razer control interface holds the most recent transaction in its feature
report, and `HidD_GetFeature` reads it back. So while Synapse is driving a
device, **polling that feature report recovers the frames Synapse is writing** —
the same information a USB capture would give, with no kernel capture driver, no
reboot, and no Wireshark. `occam_probe sniff` does exactly this, and it is
read-only: it never issues a `SetFeature`, so it cannot disturb the device or
race Synapse for control.

Two limitations follow from it being sampling rather than interception:

- Anything Synapse writes and overwrites between two polls is missed, so fast
  animations show gaps.
- The buffer holds one transaction, so the ordering of two frames that land in
  the same poll interval is not recoverable.

Neither matters for identifying *which* frame encodes a lighting state, which is
the actual goal. Keep USBPcap in reserve for questions this cannot answer, such
as the exact ordering of an initialization sequence.

### Corollary: do not probe while Synapse is animating

Because Synapse and the probe share one buffer, a `GetFeature` issued after our
own `SetFeature` can return *Synapse's* next frame rather than the reply to our
command. This is exactly what happened on the first `identify` run against the
Basilisk: every transaction id appeared to fail, because each read returned a
valid, CRC-correct `class=0x0F id=0x03` lighting frame from Synapse instead of
the expected reply.

So: **sniff** with Synapse running, but **query and replay** with Synapse
genuinely stopped.

### Synapse never goes idle, even on a static effect

Setting a static colour in Synapse does **not** stop it writing. Measured on the
Leviathan: Synapse re-sends its state as a burst of two frames — one per row,
about 15ms apart — **every 5.0 seconds**, indefinitely. A colour we write is
therefore held for at most five seconds before Synapse overwrites it.

This is easy to misread, and the sniffer used to encourage the mistake: it
reports *distinct payloads*, and a device being rewritten with unchanging
content collapses to a single distinct frame and looks idle. `sniff` now also
reports the observed write count and interval, derived from transaction-id
changes, so refresh traffic is visible:

```
925 polls over 12.0s, 3 write(s) observed, 3 distinct payload(s)
  write interval: median 4998ms, min 15ms, max 4998ms
```

The consequence for Phase 2 is not subtle: our engine cannot coexist with
Synapse on the same device. There is no "leave Synapse installed but idle"
configuration — it must be stopped or uninstalled.

It is also a useful efficiency datapoint. Razer's own software holds a static
state at one refresh burst per five seconds, which is a reasonable target for our
own "near-zero when static" behaviour.

## Worked example: Basilisk V3 (`0x0099`)

Captured with `sniff --pid 0x0099`, then reduced with `analyze`. Synapse was
running its default lighting effect.

Every frame was `class=0x0F id=0x03`, `data_size=38`. Of the 80 argument bytes,
only these moved:

```
arg[4]        constant 0x0a          zone or LED count
arg[6],  arg[7]     animated pair
arg[12], arg[13]    animated pair
arg[24], arg[25]    animated pair
```

Values ramp smoothly (`00 08 10 18 20 ... a8`) and then decay, and which pair is
active moves over time — consistent with a wave travelling across the device's
zones. Command class `0x0F` is Razer's extended matrix family.

This is a mouse, not the target device, so the decode was not pursued further.
It is recorded because it validates the whole pipeline — capture, parse, CRC,
per-offset reduction — against real traffic.

## Leviathan V2 Pro (`0x0548`) — decoded and driven

The soundbar speaks the Razer protocol at a 64-byte frame size. Its LED frame is
decoded, and **we have driven it**: writing a magenta frame turned the device
magenta, visually confirmed. Phase 1 is complete.

### Which interface

Not the vendor-defined collection, as originally predicted. The control
interface is **`MI_04`**:

| Collection | Usage page | Feature buffer | Role |
|---|---|---|---|
| `MI_04` | `0x0001` / usage `0x03` | **65** | **lighting control** |
| `MI_05 COL01` | `0xFF05` (vendor-defined) | 64 | `HidD_GetFeature` fails with `ERROR_INVALID_PARAMETER` |
| `MI_05 COL02` | `0x000C` (consumer) | 0 | volume/media keys |

The vendor-defined collection looked like the obvious candidate and is the wrong
one — worth remembering, since that heuristic holds on the mouse and keyboard.

### The LED frame

Every frame observed while Synapse animated the device was identical in
structure: `command_class=0x0F`, `command_id=0x03`, `data_size=50`, `status=0x02`,
`remaining=0`, `protocol_type=0`, `reserved=0`. **All 202 captured frames pass
the CRC check** at the 64-byte size, which is what confirms the layout.

Argument block:

```
arg[0..1]    00 00
arg[2]       row index: 0 or 1
arg[3]       start column: 0
arg[4]       stop column: 14
arg[5..49]   15 RGB triples, 45 bytes, one per column
```

`5 + 15*3 = 50`, exactly the declared `data_size`, with nothing left over. Two
rows of 15 gives **30 LEDs**, which matches the Leviathan V2 Pro's advertised
zone count.

How the alignment was pinned down: with a solid colour set in Synapse, the
argument block is a repeating 3-byte pattern, and a repeating period of 3 leaves
the *phase* ambiguous — `arg[5]`, `arg[6]` and `arg[7]` are all plausible
starts. Only `arg[5]` divides the remaining 45 bytes into a whole number of
triples with zero bytes left over. With the device set to **static green**, the
triples at that alignment read `00 ff 00`, which fixes the channel order as
**R, G, B**.

That alignment also explains the header, which the alternatives left as
unaccounted-for bytes: `arg[3]=0` and `arg[4]=14` are the first and last column
written, and `arg[2]` is the row. The byte seen toggling `0`/`1` between
consecutive frames is Synapse writing row 0 then row 1 — visible directly in a
capture, where two frames 15ms apart differ only in `arg[2]`.

**Verified by driving the device:** writing `ff 00 ff` to all 15 columns of both
rows turned the soundbar magenta. Writes are accepted with `status=success`, and
reading the frame back returns our own bytes.

With Razer software uninstalled this is now unconditional: writing a colour holds
indefinitely, and polling shows zero writes from anything else. (While Synapse
was installed it reasserted every five seconds, so a written colour reverted.)

### Effect select: `class=0x0F id=0x02`

With nothing driving it, the device's last transaction is:

```
class=0x0F id=0x02 size=6 args=01 00 03 00 00 00
```

This is the effect-select command, and `arg[2]=0x03` is spectrum cycle — the
hardware effect the soundbar falls back to when no software is controlling it.

Two things follow. First, it gives us a clean way to hand the device back to its
own animation on shutdown, rather than leaving the lights frozen on whatever
frame we wrote last. Second, and usefully, **no mode change is needed before
driving it**: per-LED `id=0x03` frames are accepted directly from spectrum-cycle
mode and take effect immediately.

Other effect ids are not yet mapped. `0x03` is the only one observed, because it
is the only one the device selects on its own.

### Procedure for capturing a new state

1. Wake the soundbar and keep audio playing so it stays enumerated.
2. `python -m occam_probe enumerate --pid 0x0548 --paths` — confirm `MI_04` is
   present with a 65-byte feature buffer.
3. With Synapse driving it, capture one state per file:
   ```
   python -m occam_probe sniff --pid 0x0548 --seconds 15 --out captures/red.jsonl
   python -m occam_probe sniff --pid 0x0548 --seconds 15 --out captures/green.jsonl
   python -m occam_probe sniff --pid 0x0548 --seconds 15 --out captures/off.jsonl
   ```
   Change the colour in Synapse between runs and leave it settled during each.
4. `python -m occam_probe diff captures/red.jsonl captures/green.jsonl` — offsets
   reported as *distinguishing* (value sets that do not overlap) are the colour
   encoding. A solid red-versus-green pair is the cleanest possible signal: only
   the colour bytes should differ.
5. Stop Synapse's Chroma service, then replay a captured frame with
   `query --class ... --id ... --args ...` and confirm the device responds.

Step 4 is where the protocol is actually decoded; steps 1-3 just produce clean
inputs for it.
