# Technical debt audit

Written at the 1.0 mark, 2026-07-26. Everything in CLAUDE.md's phase plan is
done or deliberately cancelled, and all three recovery paths (KVM switch, sleep,
soundbar power cycle) are verified on hardware.

Ordered by what would actually hurt, not by how untidy it looks. Everything in
the original "worth doing" list has since been worked through; it is kept below
with outcomes, because *why* each mattered is the useful part.

## Fixed during this audit

Two items were not debt but defects, so they were fixed rather than filed.

**`openrgb.host` / `openrgb.port` were parsed and ignored.** `main` hardcoded
`127.0.0.1:6742`, and `install.ps1` seeds both keys — so the config advertised a
setting that did nothing. Anyone who moved the SDK server would have had a silent
failure with a config file that looked correct. Now honoured.

**`ambient` and `ambientPeriod` were dead config surface.** They predated
profiles and nothing consumed them. Removed rather than wired up: profiles
superseded the idea entirely, and a setting that silently does nothing is worse
than an absent one.

## Worked through (all four "worth doing" items)

### 1. Unit tests for pure logic -- done

`tests/test_main.cpp`, built as `occam_tests`, covering `json::parse`,
`parseConfig`, and canvas geometry. 61 checks, no framework dependency.

It earned its place on the first run by catching a **real off-by-one**:
`Canvas::average` treated its rectangle as inclusive at both ends, so every
range was one cell too wide and each soundbar column averaged a slab
overlapping its neighbour's. Invisible on the hardware at this resolution, and
it would never have been found by looking. Now half-open, `[x0, x1)`.

The regression tests requiring hardware (`selftest`, `keytest`, `hotplugtest`)
remain the more important suite -- every *serious* bug here was an integration
bug -- but the pure logic is no longer only tested by accident.

### 2a. Effects were scattered across three arbitrarily-named files -- done

Effects lived in `effect.cpp` (three of them), `effects_extra.cpp` (five) and
`effect_pong.cpp` (one), with all nine classes declared in a single 450-line
header. "Extra" encoded no rule, so there was no answer to where the next effect
should go, and the header's declaration order did not match the menu order --
two mental mappings to hold at once.

Now one pair of files per effect under `src/core/effects/`, with the `IEffect`
contract alone in `effect.hpp` and shared drawing and noise helpers in
`util.hpp`. That last part fixed a real hazard: `nextRandom` and `randomUnit`
had been defined independently in two translation units, so changing one would
have silently applied to only half the effects.

The profile roster stays an explicit list in `profiles.cpp` rather than moving to
self-registration. Self-registration would make adding an effect touch one file
instead of three, but it hides the roster and makes menu order implicit -- and
being able to see every effect and its order in one place is worth more than
saving two lines of boilerplate.

Verified by capturing `preview` output for all ten profiles before and after:
byte-identical.

### 2. main.cpp doing too much -- done

The four diagnostic harnesses moved to `src/app/diagnostics.{hpp,cpp}`.
`main.cpp` is now about starting the app; diagnostics are about testing it.

### 3. Silent failure when a device is not found -- done

Devices are matched on a substring of OpenRGB's device name, so a rename would
have dropped one with no error at all. Startup now warns per expected device,
and deliberately warns in *both* failure cases -- server unreachable, and server
present but device absent -- since both leave a device undriven and only one was
previously mentioned.

### 4. Duplicated layout constants -- done

`src/core/layout.hpp` holds the desk arrangement. The keyboard's `0.35` was
previously written in `attachDevices` and again in Pong as `kFieldTop`; moving
the desk meant editing two files with no compiler error if you missed one.

## Accept as-is

**Unused blend modes.** `Overwrite`, `Alpha` and `Max` are declared and never
used, now that Phase 5 is cancelled. They are a handful of lines in one switch,
documented, and reactive compositing already justifies the layer stack. Deleting
them buys nothing.

**`Layout::Strip` and `needsRedraw`.** Both declared and effectively unread —
`needsRedraw` has no override, so it is always false. Harmless, and both are
plausible extension points. Not worth churn.

**`toJson(Config)`.** Unused; the installer writes its seed config as a literal.
Keeping it is defensible if a future "write current config" feature is wanted,
but it is currently dead. Low stakes either way.

**Threading.** The engine is not generally thread-safe, and only specific entry
points are safe to call from the message thread: `postKey` (mutex),
`notifyDeviceChange` (atomic). Everything else — including the `revalidate` calls
on device change — runs on the render thread inside `tick()`. That is correct as
written, but it is a convention held in place by comments rather than by types.
Worth remembering before adding a fifth caller.

**The Python probe harness.** Phase 1 is finished, so `occam_probe` and
`orgb_probe` are historical tools. They still work and remain the only way to
decode a new device or diagnose OpenRGB, so they stay — but they are not
maintained alongside the C++ and should not be assumed current.

## Known behaviour that is not debt

Documented so nobody "fixes" them later:

- **`kSettleWrites = 2`** means every static frame is written twice. Deliberate:
  a single dropped write left a device stranded on the previous profile.
- **The 1.2s delay after a device change** looks like a magic sleep. It is: OpenRGB
  reports devices missing if queried mid-detection.
- **Console subsystem for a tray app.** The Windows subsystem would remove the
  console but break pipe redirection, so the console is kept and hidden only when
  we own it. See `setupOutput`.
- **Reconnect backoff to 8s** is safe only because `WM_DEVICECHANGE` clears it.
  Remove the notification and hotplug becomes eight seconds of darkness.
- **The OpenRGB service restart** is the only recovery from a stale handle, and it
  needs elevation. `REQUEST_RESCAN_DEVICES` is not an alternative: it kills the
  service.
