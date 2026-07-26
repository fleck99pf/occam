# Technical debt audit

Written at the 1.0 mark, 2026-07-26. Everything in CLAUDE.md's phase plan is
done or deliberately cancelled, and all three recovery paths (KVM switch, sleep,
soundbar power cycle) are verified on hardware.

Ordered by what would actually hurt, not by how untidy it looks.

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

## Worth doing

### 1. No unit tests for pure logic

All testing is integration through the executable's modes (`selftest`,
`keytest`, `hotplugtest`, `effectstat`, `preview`), which need real hardware and
a running OpenRGB. That has been the right trade — every serious bug this project
had was an integration bug, and unit tests would have caught none of them.

But three things are pure, easy to get subtly wrong, and currently only exercised
by accident:

- `json::parse` — hand-rolled. Already shipped one real bug (a UTF-8 BOM made it
  reject the file), found by chance rather than by test.
- `parseConfig` — merge-onto-defaults semantics, range validation.
- `Canvas::sample` / `average` / `blend` — the geometry that every effect depends
  on.

A small test target over those, with no hardware dependency, would be the single
highest-value addition. **Recommendation:** add it before the next feature, not
as a rewrite of the existing integration modes.

### 2. `main.cpp` is doing too much

Roughly 500 lines holding device wiring, four test harnesses, argument parsing,
console/log setup, and the real entry point. The test harnesses in particular are
production code that only runs in test modes.

**Recommendation:** split the harnesses into their own translation unit. Not
urgent — it is readable and each piece is short — but it will get worse with the
next mode added.

### 3. Device identification is string matching

`attachDevices` finds devices with `controller.name.find("Ornata")`, and
`OpenRgbDevice` re-resolves by name plus location. An OpenRGB update that renames
a device silently drops it from our control, with no error, because "not found"
is indistinguishable from "not present".

**Recommendation:** log loudly when an expected device id resolves to nothing at
startup. Cheap, and turns a silent failure into an obvious one. Matching on VID
and PID from the location string would be sturdier still.

### 4. Sampling regions are hardcoded in `main`

The canvas regions (`0.35` for the keyboard, `0.55` for the mouse) are literals
in `attachDevices`, and Pong hardcodes the same `0.35` independently as
`kFieldTop`. Move the desk layout, and there are two places to change and no
compiler error if you miss one.

**Recommendation:** put the layout in config, or at minimum in one shared
constant. The duplication between `attachDevices` and `effect_pong.cpp` is the
part that will actually bite.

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
