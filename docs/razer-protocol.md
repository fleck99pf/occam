# The Razer control protocol, as observed here

## Frame layout

Razer peripherals take commands as 90-byte HID **feature reports**, written with
`HidD_SetFeature` and read back with `HidD_GetFeature`. On Windows the buffer is
91 bytes: a leading report-id byte (`0x00`) followed by the 90-byte frame.

| Offset | Field |
|---|---|
| 0 | status |
| 1 | transaction id |
| 2..3 | remaining packets (big endian) |
| 4 | protocol type |
| 5 | data size |
| 6 | command class |
| 7 | command id |
| 8..87 | arguments (80 bytes) |
| 88 | CRC |
| 89 | reserved |

The CRC is an XOR of bytes 2 through 87 inclusive — it deliberately excludes the
status and transaction-id bytes at the front and the CRC and reserved bytes at
the back.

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

## Leviathan V2 Pro (`0x0548`) — status

Not yet decoded. The device dropped off the USB bus during this session (see
[environment.md](environment.md)) before its control interface could be opened.

What is known: it is a USB composite device whose lighting will be on `MI_05`
`COL01`, the vendor-defined collection — not on the audio interface.

### Procedure when the device is awake

1. Wake the soundbar and keep audio playing so it stays enumerated.
2. `python -m occam_probe enumerate --pid 0x0548 --paths` — confirm a 91-byte
   feature report exists and note whether it opens read/write.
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
