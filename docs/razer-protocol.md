# The Razer control protocol, as observed here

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

This layout is documented by the [openrazer](https://openrazer.github.io/)
project (GPL-2.0). It is reproduced here as a description of the wire format —
a fact about the hardware — rather than as code taken from that project.

**This layout is confirmed, not assumed.** Frames captured live from Razer
Synapse on this machine parse cleanly against it and every one of them passes
the CRC check above.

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

So: **sniff** with Synapse running, but **query and replay** with Synapse's
Chroma effects stopped.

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

## Leviathan V2 Pro (`0x0548`) — decoded

The soundbar **does** speak the Razer protocol, at a 64-byte frame size, and its
LED frames have been captured and decoded. It has not yet been *driven* by us —
replay is the remaining step.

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
arg[0..7]    header
  arg[2]     0x00 or 0x01   toggles between frames -- bank or segment selector
  arg[4]     0x0e           constant: 14, the LED count
arg[8..49]   14 consecutive RGB triples, 42 bytes
```

`8 + 14*3 = 50`, which is exactly the declared `data_size`, so the argument block
is fully accounted for with nothing left over.

The triple boundary is what pins the decode down. Bytes vary in *pairs* —
`(9,10)`, `(12,13)`, `(18,19)`, `(21,22)`, `(24,25)`, `(27,28)`, `(33,34)`,
`(48,49)` — and every one of those pairs is the 2nd and 3rd byte of a triple
starting at `arg[8]`. The first byte of each triple stayed zero throughout, which
is simply the red channel sitting at 0 for the cyan-ish animation that happened
to be running. A pair spacing of 3 with a consistent phase is not something an
arbitrary layout produces.

**Confirmed:** frame size, field layout, CRC, command class/id, LED count, and
the RGB triple stride. **Inferred, not yet proven:** channel order within each
triple (R,G,B assumed), and the meaning of `arg[2]`. Two banks of 14 would give
28 LEDs, which is close to the device's advertised count, but that is a guess
until a frame is captured with `arg[2]` correlated against a known physical LED.

### Remaining work

Replay. Stop Synapse's Chroma service, then write a frame with known colours —
all 14 triples set to `ff 00 00` — and confirm the soundbar turns red. That
settles the channel order and proves we can drive it. Until that is done, this is
a decode of what Synapse sends, not a demonstrated ability to control the device.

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
