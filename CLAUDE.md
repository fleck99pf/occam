# CLAUDE.md

Priming doc for Claude Code sessions on this project. Read this fully before making changes. Keep it updated as decisions get made — this file is the source of truth for scope and architecture, not any one conversation.

## Project

A replacement for Razer Synapse: a lightweight, always-on Windows service/app that drives RGB lighting and animations for a fixed, known set of personal peripherals, with clean handling of USB hotplug (KVM switching) and eventual game-driven lighting takeovers. Goal is to fully uninstall Synapse when done.

This is a personal tool for exactly the hardware listed below — not a general-purpose RGB SDK. Don't add abstraction for devices we don't own.

## Hardware inventory

| Device | Role | Backend | Participates in |
|---|---|---|---|
| Razer Ornata V2 | keyboard | OpenRGB (already supported) | ambient + reactive |
| Razer Basilisk V3 | mouse | OpenRGB (already supported) | ambient only |
| Razer Leviathan V2 Pro | soundbar, RGB only | **unsupported anywhere** — needs our own protocol reverse-engineering (see Phase 1) | ambient + reactive |

These are defaults, not hardcoded — see "Per-device effect participation" under Architecture. Keyboard and mouse sit on a KVM switch and will disconnect/reconnect frequently.

The Leviathan is not on the KVM, but **it is not always connected either**: observed on 2026-07-24 to power down when idle and vanish from the USB bus entirely (HID collections, composite device, and audio endpoint all gone), returning only when woken. Treat its hotplug behaviour as no less demanding than the KVM devices', and expect it to be absent for long stretches. Device PIDs: Ornata V2 `0x025D`, Basilisk V3 `0x0099`, Leviathan V2 Pro `0x0548`, all under vendor `0x1532`.

## Goals, in priority order

1. **Leviathan probe harness** — automate capturing and decoding the Leviathan V2 Pro's RGB USB protocol. Just enough to drive it ourselves; no upstream contribution planned.
2. **Controller application** — our own C++ app owns a single animation tick loop and pushes frames to all three devices through a unified device abstraction (OpenRGB-backed for keyboard/mouse, direct HID for the Leviathan). We do not run OpenRGB's Effects Plugin live alongside our engine — one process owns animation state, full stop (see "Animation engine" under Architecture for why). Pattern math (breathing curve, rainbow phase, ripple falloff, etc.) can be ported from the open-source OpenRGB Effects Plugin as reference rather than derived from scratch, but the tick loop, state, and per-device dispatch are ours.
   - Effect categories are at minimum **ambient** (always-running background animation) and **reactive** (responds to input — keypresses, clicks, etc.). Each device has a configurable set of categories it participates in — this is a per-device setting in the config, not a hardcoded assumption. Default participation is in the hardware inventory table above; it should be user-editable without a rebuild.
   - ~~Stretch: game/app takeover~~ — **cancelled 2026-07-25.** Out of scope.
3. **Robust hotplug handling** — keyboard/mouse arrival and removal (KVM switching) must never crash, leak handles, or require a restart. Leviathan disconnect (e.g. PC reboot / device power loss) same treatment.
4. **Efficiency** — this runs 24/7 in the background. Target: effectively idle CPU (event-driven, no busy-polling animation frames faster than the eye needs, ~30-60fps cap on active animations, near-zero when static), small resident memory footprint. Avoid polling loops where an OS notification (WM_DEVICECHANGE / OpenRGB hotplug callback) will do.
5. **Production packaging** — installable, runs at logon via a Scheduled Task, with clean uninstall. This is meant to fully replace Synapse, so no lingering dependency on Razer software once done.

## Non-goals

- No support for Razer devices we don't own.
- No cross-platform support (Windows only, at least for v1).
- No reimplementing OpenRGB's SDK server — we're a client of it for keyboard/mouse.
- No key rebinding / macro / DPI management — RGB and animation only, matching the original ask.

## Architecture

**Animation engine:**
- One engine, one process, one tick loop. Do not run OpenRGB's Effects Plugin live alongside our own animation logic — that creates two independent clocks that have to be kept in sync for the Leviathan to look unified with the keyboard/mouse, complicates game takeover (would need to preempt two systems instead of one), and costs more resident memory/CPU for overlapping work. OpenRGB itself is still used, but only as an I/O backend (SDK, headless/`--server`, no GUI needed) for the keyboard and mouse — not as the thing deciding what color anything is.
- Reference, don't run: OpenRGB's Effects Plugin (GPL, GitLab `OpenRGBDevelopers/OpenRGBEffectsPlugin`) is a good source for pattern math — breathing curves, rainbow phase shifts, reactive ripple falloff from a keypress. Port the logic for personal use; don't vendor/link its code wholesale, and don't treat it as a live dependency.
- **Per-device effect participation.** Every device declares which effect categories it takes part in — at minimum `ambient` and `reactive` — as config, not code. Example shape (exact schema TBD in Phase 2):
  ```json
  {
    "ornata_v2":    { "ambient": true,  "reactive": true },
    "basilisk_v3":  { "ambient": true,  "reactive": false },
    "leviathan_pro":{ "ambient": true,  "reactive": true }
  }
  ```
  The engine computes ambient frames for all `ambient`-participating devices in lockstep (shared phase/timing so they read as one animation), and independently fires reactive frames only at devices with `reactive: true` when the triggering input event happens — a keypress reactive effect should not touch the mouse's LEDs even though the mouse is otherwise in the ambient rotation. Reactive effects that need a per-key matrix (e.g. ripple) are inherently keyboard-shaped; for devices without an addressable matrix (mouse zones, Leviathan's zones) reactive participation should map to a simpler cue — flash/pulse rather than a literal ripple — not fail or be silently ignored.

**Language split:**
- **Controller app: C++.** This is the always-on process; efficiency matters most here, and the user is a game engineer comfortable in C++ with VS2026 already set up. Use it.
- **Leviathan probe harness: Python is fine.** This is a dev-time tool (parsing USBPcap/Wireshark captures, diffing packets, driving experiment loops against the device), not something that runs in production. Optimize for iteration speed here, not runtime efficiency.

**Process model:**
- Single-user desktop, no pre-login lighting requirement — run as a **logon-time Scheduled Task** (interactive session, not a Windows Service). Simpler packaging, normal debugging (F5, console output), no Session 0 isolation issues for device notifications. Revisit as a service later only if boot-time-before-login lighting becomes a real want.
- One always-on core process (`RGBControllerApp` or similar): owns animation state machine, talks to OpenRGB's SDK (TCP, localhost) for keyboard/mouse, talks directly to the Leviathan over HID (hidapi or raw HID via SetupDi/HidD Windows APIs) once its protocol is known.
- Task Scheduler config should enable "restart on failure" (a few retries with backoff) as a lightweight substitute for the crash-recovery a service would give for free.
- OpenRGB itself: run as a dependency (its own SDK server), not something we reimplement. Confirm whether OpenRGB can itself run headless/as-a-service at boot — check before assuming we need to babysit its process lifecycle too.
- Config/animation profiles as data (JSON or TOML), not recompiled code — should be editable without a rebuild.
- No IPC surface. The game-takeover goal it existed for is cancelled.

**Hotplug:**
- Windows: listen for `WM_DEVICECHANGE` (device arrival/removal) rather than polling `hidapi` enumeration on a timer.
- Reconnect must restore the current animation state to the device, not just resume blindly — assume the device forgot everything (Synapse being closed can reset device state, and raw power-cycle definitely does).
- Every device write path needs a "device is gone" failure mode that doesn't take down the whole service — isolate per-device I/O so one flaky USB port doesn't kill lighting on the others.

## Phase plan

**Phase 0 — scaffolding.** Repo layout, build system (CMake, since VS2026/MSBuild-only would be an odd choice for eventual OpenRGB interop code), OpenRGB installed locally and confirmed controlling keyboard + mouse manually via its own UI first, before writing any of our own code. Don't debug our client against an unverified OpenRGB setup.

**Phase 1 — Leviathan probe. DONE.** The soundbar is decoded and we can drive it.
- **The Leviathan speaks the Razer protocol at a 64-byte frame size rather than 90**, on interface `MI_04` — *not* the vendor-defined `MI_05 COL01`, which rejects `HidD_GetFeature`. Its LED frame is `class=0x0F id=0x03`, `data_size=50`: `arg[2]` row (0/1), `arg[3]`/`arg[4]` start/stop column (0/14), and 15 RGB triples at `arg[5..49]`. Two rows of 15 = **30 LEDs**. Verified by writing magenta and watching the device turn magenta. Details in `docs/razer-protocol.md`.
- Report size is per-device and must be read from the HID descriptor, never assumed. Hardcoding 90 is what made the Leviathan appear to have no control interface at all.
- **Synapse reasserts its lighting state every 5 seconds even on a static effect** (a burst of two frames, one per row). There is no configuration where Synapse is installed but idle, so our engine cannot share a device with it — it has to be stopped or uninstalled. Corollary for the probe: a "quiet-looking" capture may just be identical content being re-sent; `sniff` reports observed write count and interval, not only distinct payloads.
- **Wireshark + USBPcap turned out to be unnecessary.** A Razer control interface holds its most recent transaction in the HID feature report, so polling `HidD_GetFeature` while Synapse drives a device recovers the frames Synapse is writing — no kernel capture driver, no reboot, no Wireshark. `occam_probe sniff` does this and is read-only. Keep USBPcap in reserve only for questions sampling cannot answer, such as exact ordering within an init sequence.
- Capture one file per lighting state (solid color A, solid color B, built-in animation, off), then `occam_probe diff` two of them: offsets whose value sets do not overlap are the state encoding.
- Corollary: **sniff with Synapse running, but query/replay with Synapse's Chroma effects stopped** — both write to the same buffer, so our reply reads get clobbered by Synapse's frames otherwise.
- Validate by replaying the isolated payload against the real device, independent of Synapse.
- Findings are documented in `docs/razer-protocol.md` and `docs/environment.md`.

**Phase 2 — controller core.** Device abstraction (`IRgbDevice`) with two implementations: OpenRGB-backed (keyboard/mouse) and direct-HID (Leviathan). Ambient animation driving all `ambient`-participating devices in sync, plus reactive effects respecting per-device `reactive` participation. The config schema is a foundational piece here, not a later polish pass. Design decided 2026-07-25 — see "Phase 2 design" below.

## Phase 2 design

**Interaction: tray-resident.** The app lives in the system tray; right-click gives a menu to switch the active profile. This is not just UI convenience — a tray icon needs a hidden window and a message loop, and `WM_DEVICECHANGE` hotplug (Phase 3) needs exactly the same thing, so one hidden window serves both. Message pump on the main thread; the animation tick runs on its own thread, because `WM_TIMER`'s ~15ms resolution cannot hold a steady 60fps.

**A preview window, toggled from the tray.** Three devices sampling one shared field is the central idea here and is otherwise invisible, so there is a live view of the canvas with each device's actual frame stacked beneath it. Built to be watched rather than to diagnose, though it does both. Four things about it are deliberate: panes share a **pixel width** rather than a cell size, so columns correspond vertically and a burst at one canvas column can be seen landing on particular keys and blooming at the same place on the bar; scaling is **integer and nearest-neighbour**, because smoothing would show a continuous field where the data is 384 discrete cells; cells are **inset by a pixel** instead of separated by gridlines, since most content is near-black and any drawn line would outshine it; and dim values are lifted by a **gamma curve** rather than a multiplier, because a value that reads clearly on an LED in a dim room is nearly black on a monitor. A linear 2x was tried first and is wrong for this: Plasma sits near 0.5, so doubling drives most of it to white and flattens exactly the contrast a keypress adds on top — the reaction was still happening, the preview simply could not show it. Gamma brightens the low end harder and never clips. The engine publishes snapshots under a lock at ~25Hz and **only while the window is open**, so a closed preview costs one relaxed atomic load per tick. This is not an IPC surface and does not reopen the cancelled Phase 5.

**Input: Raw Input, never a global hook.** Use `RegisterRawInputDevices` with `RIDEV_INPUTSINK` to observe keypresses without focus. Do *not* use `WH_KEYBOARD_LL`: a low-level hook sits in the input path, can add latency if it stalls, and reads as a keylogger to antivirus heuristics — unacceptable for a process that runs at logon forever. We need only "which physical key, when", to map to an LED position. Never map to characters, never retain anything. The raw-input handler must not block; it posts to a queue the render thread drains.

**The desk is one canvas, but devices sample it differently.** Effects render into a single low-res canvas and each device reads from it — that shared field is what makes three devices read as one system. What differs is *how* each device samples, because their physical character differs:

| Device | LEDs | Sampling | Character |
|---|---|---|---|
| Ornata | 6 x 22 | `Point` — bilinear at each key's coordinate | the only crisp display; real 2D pixels |
| Leviathan | 2 x 15 | `HorizontalWash` — each column averages a wide slab of canvas | **ambient background glow**, horizontal position only |
| Basilisk | 11 scattered | `Ambient` — broad average of the field | overall tint and sparkle; no position at all |

**The soundbar is not a row of pixels.** It throws indirect light that reflects off a black surface, so it reads as a background glow, never as detail. It *is* genuinely useful for horizontally-oriented effects — a wave or gradient travelling left-to-right lands well, since it has 15 columns of horizontal position — but it can never be crisp, and nothing should depend on its two rows as vertical resolution. Hence `HorizontalWash`: per column, average a broad region of the canvas rather than point-sampling. Physically that *is* what a diffuse reflector does, so the sampling model matches the optics.

The consequence for effects: anything spatially crisp or cellular must give the bar a **derived** signal, not a downsample. Game of Life cells at 15 columns would be mush; instead the bar takes something summarising the simulation — horizontal density of live cells, or overall population as a glow. Continuous effects (plasma, gradients, fire, metaballs, the vaporwave sunset) need no special handling: a wash of them already looks right.

The mouse gets no spatial pretence and no multi-pixel effects — its LEDs are physically scattered. Overall tint plus optional starlight/sparkle, and essentially no reactivity.

**Layers and blending.** Ambient renders the base layer; reactive composites on top. Every layer has a blend mode, with `Overwrite` as one of them rather than the only behaviour. (This was originally also justified as groundwork for the Phase 5 takeover; that is cancelled, but the layer stack earns its place on reactive compositing alone.)

**Effects are code, profiles are data.** A profile is a config entry naming an effect plus a palette and parameters, so colours and speeds retune without a rebuild (per "Config/animation profiles as data"). Effect *logic* — Game of Life rules, fire propagation — stays in C++ where it belongs. One effect can back several profiles via palette swaps.

**Design intent: interesting, not distracting.** This is a work machine. Ambient motion should be slow and peripheral; nothing should pull the eye during focused work.

**The profiles:**

0. **Off** — every LED black, no reactivity at all. Not "hand back to the device", which would leave it spectrum-cycling: we keep control and hold it dark. This is also the cleanest exercise of the idle path — a static all-black frame should be written once and then *nothing* until the profile changes, which is exactly the "near-zero when static" target. If Off ever shows measurable CPU, the frame-skipping logic is broken.
1. **Focus** — near-static. One dim colour, very slow shallow breath (a few percent, ~30s period). Pressed key lights and fades over ~250ms; no ripple, no neighbours. Bar and mouse static.
2. **Vaporwave** — soundbar is the sunset (magenta-to-cyan gradient, slow-drifting sun); keyboard is the perspective grid, horizon at the top row, lines converging and scrolling toward the user. Cyan keypress ripples over magenta — the one profile where a wide ripple belongs.
3. **Circuit traces** — dim static cyan PCB-trace pattern with packets travelling across it. Static base, sparse motion, low distraction. Packets run on **six lanes, one per key row**, not on canvas rows: the original pulses used single canvas rows, a third of which lie above the keyboard's band and were visible only as a faint bar wash, and the rest straddled two key rows and blurred across both. Good packets run left to right in a teal-to-green band; about one spawn in five is a red "bad" packet running right to left (at most two live). Any packet may make one turn to another lane, at the same speed in cells per second. A good and a bad packet meeting head-on both end in a small spray of sparks — half in each colour, since an average of teal and red is grey — plus a dim derived flash on the bar at that column. Collision is judged on the heads' paths over the whole tick, not their end positions: head-on packets close at the sum of their speeds and can swap places within one frame. Each packet's trail is max-blended before it is added, because adding overlapping samples directly whitens the packet. At these settings collisions run at roughly four a minute.
4. **Game of Life** — 6x22 is a good size for it, not a compromise. **Keypresses seed live cells**, so typing feeds a background simulation; interaction and art are the same thing rather than a flash bolted on. Settles into still lifes and blinkers when idle.
5. **Plasma** — demoscene sine field. Smooth, resolution-independent, nearly free, palette-mapped so one effect yields several looks.
6. **Fire** — rises from the keyboard's bottom row with the soundbar as smoke/glow above. Soft, so it reads well at low resolution. Reads as **three to five separate fires** rather than one wall, and that needed the *source* changed rather than the look tuned: per-column fuel was an independent random walk, which is spatially uncorrelated by construction, so however the threshold cut it the gaps fell at random and it always read as one ragged wall. Discrete drifting sources give it structure. Three of their parameters are set by arithmetic rather than taste — sources sit 6.4 columns apart, so sigma must stay near 1.5 or the midpoint between neighbours never drops below the ignition threshold and they merge; each is tethered to its own slot, because an unbounded drift lets all five migrate together within a minute and pile up at one end; and the threshold had to come *down* when they narrowed, since far fewer lit columns left the board dark 99% of the time. The wall still appears on its own when several drift close while burning hard, which is the only way it should.
7. **Metaballs** — two or three blobs drifting and merging, lava-lamp style. Very readable at low density. Hue band deliberately fixed at the violet-to-magenta end: it previously shared colours with Plasma from both directions (a *blue* core at hue 0.56 sat inside Plasma's range), which made the two profiles hard to tell apart. Plasma now owns green-to-blue-cyan and stops short of violet, leaving a clear gap.
8. **Fireworks** — night sky with drifting cloud and a fixed moon; keypresses launch shells that burst over the keyboard. The whole canvas is sky rather than sky-over-ground, so shells rise from below the bottom edge and "the ground" is off-camera. Three decisions worth keeping:
   - **The idle state is a starfield, and its parameters come from the hardware.** Drifting cloud filled this role first and was removed: cloud is diffuse by construction, so on the keyboard — the one device that can render anything crisp — it only ever arrived as an even glow, spending that device's single advantage on what it is worst at. Stars replace it, subject to two constraints that are *not* free choices. A star must be **at least a key wide** (~1.3 canvas cells) or bilinear point-sampling smears it between keys into a general brightening with no star visible anywhere; and stars must be **actively held apart**, because uniform random placement clusters by nature and at this density a cluster is one blob rather than a constellation — hence best-candidate sampling rather than plain random. Even so this remains the calmest animated profile by measured motion, lively only while you type.
   - **Burst height is compressed, not mapped one-to-one.** A bottom-row key bursting at its own height has no visible rise, and banning the bottom row would make the spacebar — the most-pressed key — inert. Key row maps onto `[0.40, 0.74]` instead. The *column* carries the "my key did that" association; it is exact and untouched, so compressing height costs almost nothing.
   - **The soundbar's flash is derived, and this is forced, not stylistic.** A burst below y=0.55 is invisible to the bar and one above is averaged down to nearly nothing, so a downsample gives it no reaction at all. Instead a broad horizontal gaussian is painted into `y < 0.32` — a strip nothing else samples — positioned at the burst's column, since horizontal placement is the bar's one real capability.

   Rate limiting is a token bucket (capacity 3, one per 0.7s) plus a hard cap of 5 live shells, rather than a fixed cooldown: a bucket lets a typed word throw a volley and then fall quiet, which is how real displays behave. Keys that do not earn a shell still get a small warm ember, so the keyboard never feels dead. Autonomous launches are gated on 60s of *true* idleness — fireworks going off while you are reading would be exactly the distraction this profile is meant to avoid.
9. **Pong** (horizontal and vertical) — two profiles from one effect.
10. **Snowfall** — sparse flakes, each at least a key wide, drifting down with sway; they settle in a bank along the keyboard's bottom row. The bank melts in proportion to its depth, so it reaches an equilibrium a little under one key row deep (hard cap: one key row) instead of slowly filling the keyboard. A keypress knocks a few flakes up from that key. Every 2–3 minutes — and once a few seconds after the profile starts — a sleigh crosses the top key row — warm body, three reindeer ahead with the lead one red, a sparkle trail — and the bar gets a matching warm streak at its column, derived for the same reason as the Fireworks flash. The bar otherwise holds cold moonlight.
11. **Christmas lights** — three strands on key rows 0, 2 and 4, a bulb about every second key, staggered so none line up vertically. Classic red/green/blue/amber/warm-white at full saturation, a slow independent twinkle, and a gentle chase along one strand every 30–60s. A keypress flares the nearest bulb for ~0.5s. The bulbs sit outside the bar's region, so the bar gets a derived warm window glow with faint bulb colours drifting through it.

**Categories and pins.** The tray menu groups profiles into **Tech** (Circuit, Game of Life, Vaporwave, both Pongs), **Organic** (Plasma, Metaballs, Fire) and **Seasonal** (Fireworks, Snowfall, Christmas lights) submenus. Off and Focus stay at the top level, because they are utilities rather than artwork and Off must never be buried. A category is a field on `Profile` in `profiles.cpp`, which is code, not config. Up to **five** profiles can be pinned as favourites shown above the categories, in pin order; a pinned profile still appears in its category too. Pins live in the per-user `state.json` next to the last profile, and both are always written together through `TrayApp::saveState()`, because writing either alone once silently erased the other. Pin through the "Pin/Unpin" item, which acts on the active profile, or by **right-clicking any profile item, which toggles its pin and never selects it**. That means right-click no longer selects, a trade accepted deliberately: an accidental pin is harmless and visible the next time the menu opens.

**Additive drawing whitens colour, and brightness metrics hide it.** Anything drawn with `addLight` accumulates and clamps per channel, so overlapping shapes lose hue long before they lose brightness: a dozen coincident embers at saturation 0.72 drive the off-channels high enough to read as white. Two defences, both learned from Fireworks — keep additive particle colours near maximum saturation, and avoid spawning them at an identical point. Note also that a mean-of-RGB brightness threshold *selects against* saturated colour (a full red averages 0.33), so gating any colour measurement on it reports the washed-out cells and calls it the average; `effectstat`'s `sat` column gates on the strongest channel instead.

Reactivity is keypress-driven, and **only the up-to-down transition counts**. Raw Input delivers a fresh make code for every auto-repeat, so a held key used to arrive as a stream of keypresses — Game of Life seeded cells continuously, and any rate-limited effect would drain its budget on one key.

**Deciding this belongs to `Engine::postKey`, not the input handler.** Callers forward every make and break they see and decide nothing; the engine decides what counts as a keypress. It sat in `TrayApp` first, which meant the rule was a property of one caller rather than of the API — the synthetic input in `keytest` bypassed it entirely, and the mouse-button source anticipated below would have silently missed it. Keeping the pressed-set in the engine also makes held state available should an effect ever want it (hold-to-charge, hold-to-seed), rather than discarding it in the UI layer. Mouse clicks and wheel events are acceptable triggers for profiles that want a global reaction. No time-of-day or automatic profile switching — switching is manual, via the tray.

**Later, not now:** low-res GIFs as an effect source are viable (decode offline to a frame array, ship as data) and should wait until the canvas and effect framework exist, at which point it is an addition rather than a design question.

**Phase 3 — hotplug hardening. DONE**, with one finding that shapes the architecture.

- **OpenRGB cannot recover from a KVM switch, and this is not fixable from our side.** It opens device handles when it first detects hardware and never re-detects. After the keyboard leaves and returns, OpenRGB still lists the controller at the same index and the same location, accepts writes, and lights nothing. Verified with occam stopped entirely: painting the keyboard directly through the OpenRGB SDK did nothing.
- A stale controller is **indistinguishable** from a healthy one through the SDK, so "detect and recover" is impossible. The only reliable remedy is restarting the OpenRGB service, which occam now does — triggered not by a failure (undetectable) but by one of its devices going absent → present on the USB bus.
- **Never send `REQUEST_RESCAN_DEVICES` (packet 140).** It looks like the obvious fix and it *killed the OpenRGB service outright*, taking keyboard and mouse lighting down until the service was restarted by hand. The rescan API is deliberately absent from our client so it cannot be reached for again.
- Restarting a service needs elevation, which is why Phase 4's Scheduled Task must use **"run with highest privileges"**. Unelevated, occam detects the shortfall at startup and says so rather than pretending to work.
- Our own direct-HID devices need none of this: the soundbar re-enumerates correctly on its own, which is the argument for owning the I/O path where we can.
- Reconnection backs off geometrically to 8s, cleared by `WM_DEVICECHANGE`, because `connect()` enumerates USB and retrying per tick is exactly the polling the efficiency guardrails forbid.
- **"Present on the USB bus" is not "ready to be claimed", and restarting OpenRGB too early is worse than not restarting at all.** Observed 2026-08-03: a KVM switch fired `WM_DEVICECHANGE`, occam restarted the service immediately, and OpenRGB came up while the Ornata was still enumerating — so it claimed the mouse and never saw the keyboard. Because OpenRGB detects once and never re-detects, that miss is *permanent*, and because occam's arrival edge had already been consumed it never retried. Lighting stayed dead for 41 minutes with every device healthy on the bus. Two corrections, both needed: **wait for the bus to go quiet** (a switch enumerates over a second or more, in stages) before restarting, and **verify afterwards** that every present device was actually claimed, retrying if not. Verification is the part that converges — any restart can lose the race on a slower device or a busier machine, and unverified it fails silently and permanently.
- The tray menu carries **"Restart OpenRGB service"** as the manual counterpart, forced past the rate limit because a person choosing it is neither a bounce nor a loop. It is greyed rather than hidden when unelevated, so the item says "this process lacks the privilege" instead of looking absent. A balloon reports the outcome — raised for a restart the user asked for, or for *any* restart that failed, since a silent failure is exactly what let the 2026-08-03 outage run for 41 minutes.
- A device absent from the USB bus must never count as a failed claim. Switched away on the KVM is the ordinary state, and treating it as a fault restarts the service in a loop for as long as the desk sits unused.

**Phase 4 — packaging.** `scripts/install.ps1` and `scripts/uninstall.ps1`, both requiring elevation.

- The Scheduled Task runs **at logon with highest privileges**. Not cosmetic: restarting the OpenRGB service after a KVM switch or a resume needs elevation, and a task grants it with no UAC prompt. Restart-on-failure (3 attempts, a minute apart) substitutes for the crash recovery a real service would give for free.
- The binary is copied to `%PROGRAMFILES%\occam` rather than run from the build tree. Pointing a logon task at build output means a rebuild silently changes what starts at logon, and a failed build can leave nothing to start at all.
- Config at `%PROGRAMDATA%\occam\config.json` — machine-wide, since it describes this desk's hardware rather than a person's preferences. Seeded on install only when absent; never overwritten. Per-user UI state (the last selected profile) stays separate at `%APPDATA%\occam\state.json`, because the app rewrites it constantly and must not clobber a hand-edited config.
- Uninstall keeps config and state unless `-Purge` is passed. Deleting settings someone hand-edited is not an uninstaller's business by default.
- **A logon task races Explorer, and losing that race costs the tray icon permanently.** Observed 2026-07-30: occam and `explorer.exe` started in the same second, `Shell_NotifyIcon(NIM_ADD)` ran before the taskbar existed, and the app spent the next day running with no way to reach it. Handling Explorer's `TaskbarCreated` broadcast is mandatory, not a nicety — it covers both this race and an Explorer restart. Because the task runs with highest privileges, the window is high integrity while Explorer is medium, so `ChangeWindowMessageFilterEx(hwnd, TaskbarCreated, MSGFLT_ALLOW, ...)` is also required or UIPI drops the broadcast. **This failure is invisible when running unelevated from the build tree**, which is why it survived to v1.0.
- Razer software removal is already done and recorded above; nothing further is needed for that.

> **Razer software was fully uninstalled on 2026-07-25** (Synapse, Chroma, Cortex, Axon), and the resulting state is verified in `docs/environment.md`. The Basilisk kept its onboard pointer settings including the deliberate 500 Hz polling rate; device mode reset itself to normal; nothing writes to the Leviathan any more; OpenRGB is unaffected. The Ornata's control interface is **still** access-denied, confirming that restriction is Windows', not Razer's — do not go looking for a direct-HID path to the keyboard.

> **Historical note — Synapse was safe to uninstall.** The gate on this was Phase 1: Synapse was the only thing that could drive the Leviathan, and the probe decoded the protocol by observing it. That is done and the decode is confirmed by driving the device ourselves, so Synapse is no longer the sole source of ground truth. Keep `docs/razer-protocol.md` as the record — it is what replaces Synapse's knowledge. Uninstalling is in fact now *required* for Phase 2 on the Leviathan, since Synapse overwrites the device every 5 seconds and cannot be made idle.

**Phase 5 — cancelled.** Game takeover (IPC surface, foreground-app hooks) is explicitly out of scope; do not build toward it. The layer stack with blend modes stays, because it is what makes reactive compositing work and it is already paid for — but no IPC surface, and no design compromises made in anticipation of one.

## Efficiency guardrails

- No animation tick loop running faster than needed. Cap frame rate; sleep between frames rather than spinning.
- No per-frame heap allocation in the animation hot path.
- No polling where a callback/notification exists (OpenRGB hotplug events, Windows device notifications).
- Profile before optimizing, but keep the above as defaults from the start rather than retrofitting.

## Open questions to resolve early

- ~~Does the Leviathan V2 Pro expose RGB control over the same USB interface as audio, or a separate HID interface?~~ **Answered: a separate one.** It is a USB composite device — `MI_00` SFU/firmware, `MI_01` MEDIA (the audio function), `MI_04` a plain HID collection, and `MI_05` splitting into `COL01` (vendor-defined usage page) and `COL02` (consumer control). Lighting will be on `MI_05 COL01`; Razer control traffic always lives on a vendor-defined usage page. Still to confirm once the device is awake: that it exposes a 91-byte feature report and opens read/write.
- ~~Can OpenRGB run headless and be installed as its own boot-time service?~~ **Answered: yes.** It is installed and running as an Automatic Windows service under `LocalSystem`, SDK server on `6742`, with both target devices claimed and in Direct mode. We do not manage its lifecycle — it is an ordinary service dependency.
- ~~Confirm OpenRGB's SDK client protocol version before writing our C++ client.~~ **Answered: protocol version 4.** Request 4 and refuse to run against a server offering less rather than degrading silently — the controller-data blob's layout changes between versions, so a mismatched parser reads garbage instead of failing cleanly.
- **New:** Windows denies write access (`ERROR_ACCESS_DENIED`) to the Ornata's control interface, because it treats those collections as the system keyboard. OpenRGB drives that exact same interface only because its service runs as `LocalSystem`. Since our controller runs as a logon-time Scheduled Task in the user's session, **direct HID is not available as a keyboard fallback at all** — going through OpenRGB is the only option short of running elevated. The probe harness cannot be pointed at the Ornata either.
- **New:** the OpenRGB SDK server binds `0.0.0.0:6742` by default, with no authentication. Windows' default-deny inbound firewall normally keeps that off the LAN, but `--server-host 127.0.0.1` on the service's binary path closes it off regardless of firewall state. Nothing here needs it off-box.
