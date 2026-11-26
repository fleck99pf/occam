# Menu categories & pinning, Circuit v2, two holiday profiles

Date: 2026-11-26. Status: design, awaiting approval.

Three independent pieces of work, built in this order:

1. Tray menu: profile categories plus pinned favourites.
2. Circuit traces v2: lanes, packet colours, bad packets, lane changes, collisions.
3. Two new Seasonal profiles: **Snowfall** (with an occasional sleigh) and **Christmas lights**.

All three respect the existing design intent in CLAUDE.md: "interesting, not
distracting", effects are code / profiles are data, no per-frame heap
allocation, and devices sample one shared 32x12 canvas.

Relevant geometry (from `src/core/layout.hpp`): the keyboard samples canvas
`y in [0.35, 1.0]` by point sampling (6 key rows over ~7.8 canvas rows, ~1.3
cells per key row); the soundbar samples `y in [0, 0.25]` as a horizontal wash;
the mouse samples the lower-right `[0.55..1, 0.55..1]`.

---

## 1. Tray menu: categories and pins

### Why
The flat list has grown to 11 entries and is about to grow further. Grouping
keeps it navigable; pins keep the handful actually used one click away.

### Categories

| Placement | Profiles |
|---|---|
| Top level, uncategorised | Off, Focus |
| **Tech** | Circuit traces, Game of Life, Vaporwave, Pong (horizontal), Pong (vertical) |
| **Organic** | Plasma, Metaballs, Fire |
| **Seasonal** | Fireworks, Snowfall, Christmas lights |

Off and Focus stay top level because they are utilities rather than artwork,
and Off is the "make it stop" item that must never be buried.

Category is a property of the profile in `src/app/profiles.cpp` (an enum field
on `Profile`: `None`, `Tech`, `Organic`, `Seasonal`). Order within a category
follows the existing `profiles()` list order, which is not reordered; Snowfall
and Christmas lights are appended after Fireworks. Profile ids are unchanged, so saved
`state.json` profile selections keep working.

### Menu layout

```
occam — Plasma                 (disabled title, as today)
───────────────
  Fire                         ← pinned, in pin order (0–5 items)
✓ Plasma                       ← checked if active
───────────────                (omitted when nothing is pinned)
  Off
  Focus
───────────────
  Tech      ▸
  Organic   ▸
  Seasonal  ▸
───────────────
  Pin "Plasma" / Unpin "Plasma"
───────────────
  Preview window
  Restart OpenRGB service
  Restart occam
  Exit
```

- Every profile item keeps its colour chip, and the active one is checked
  wherever it appears: in pins, at top level, and inside its category
  submenu. The category item holding the active profile is also checked, so you
  can see where the active profile lives.
- A pinned profile still appears in its category as well. Pins are shortcuts,
  not moves.

### Pinning interaction (option C, chosen)

- **Visible path:** one main-menu item acts on the *active* profile and reads
  `Pin "<label>"` or `Unpin "<label>"`. When 5 are already pinned and the
  active profile isn't one of them, it reads `Pin "<label>" (5 max)` and is
  greyed out.
- **Shortcut:** right-clicking any profile item, whether in a category
  submenu or the pinned block, toggles its pin without activating it. This
  uses `WM_MENURBUTTONUP`, which requires showing the menu with
  `TPM_RECURSE` and **dropping `TPM_RIGHTBUTTON`**: right-click no longer
  selects a profile, and only left-click does. Accepted deliberately (decided
  2026-11-26): an accidental pin is harmless and visible the next time the menu
  opens, and left-clicking items in a menu opened by right-click is the usual
  habit anyway. After a right-click toggle, the menu closes and the change
  takes effect the next time the menu opens. *(Builder's call: if keeping the
  menu open and rebuilding it in place turns out to be simple, that is
  preferred; closing is acceptable.)* Right-clicking a full set (5 pinned)
  to add a 6th does nothing except show a brief balloon saying favourites are
  full.
- Off and Focus can be pinned like anything else (harmless, and simpler
  than special-casing them).

### Persistence
Pins live in per-user `%APPDATA%\occam\state.json`, alongside the selected
profile, because they are UI preference, not desk configuration:

```json
{
    "profile": "plasma",
    "pinned": ["fire", "plasma"]
}
```

- On load, unknown ids are dropped, duplicates removed, and the list is
  truncated to 5. A missing `pinned` key means no pins.
- Saved immediately on every pin change, using the same best-effort semantics
  as the profile save.
- The pin-list rules (add, remove, cap at 5, dedupe, sanitise against known
  ids) should be a small pure function or class so they can be unit-tested in
  `tests/test_main.cpp` without touching `%APPDATA%`.

---

## 2. Circuit traces v2

### Why
The current Circuit is calm but monotonous: identical cyan pulses on fixed
rows. The goal is more texture and the occasional small story (a bad packet
meets a good one) while staying a low-distraction work profile.

### Findings that shape the change
- Pulses currently run on single canvas rows `0..11`. Rows 0–3 are above the
  keyboard's sampling region, so roughly a third of pulses are invisible on the
  keyboard and appear only as a faint bar wash. Pulses on the remaining rows
  often straddle two key rows and blur across both.
- Pulses already get a per-packet speed in `[0.25, 0.65]`.

### Lanes
Packets travel on **6 lanes, one centred on each keyboard row**:
`laneY(i) = 0.35 + (i + 0.5) / 6 * 0.65` in normalised canvas height,
converted to canvas cells. Drawing uses subpixel soft points/coverage
(`fx::addSoftPoint` or equivalent) so a packet lands squarely on its key row.
The static PCB base is unchanged.

### Packets
- **Good packets** spawn at the left edge and travel right. Each gets a colour
  drawn from a teal-to-green band (approx. hue 0.40–0.55, high saturation),
  so packets are visibly different from one another while still clearly
  family. Saturation stays high because additive overlap whitens colour (see
  CLAUDE.md, "Additive drawing whitens colour").
- **Bad packets** spawn at the right edge and travel left, red to red-orange
  (approx. hue 0.97–0.05). Roughly 1 in 5 spawns. Never more than 2 bad
  packets live at once.
- **Speed:** keep the per-packet base speed spread, slightly tightened so the
  slowest packet isn't sluggish. Add a gentle per-packet drift during the
  run (speed wanders ±~15% on a slow sine or random walk), so packets in
  view visibly overtake and lag one another.
- **Live cap:** raised from 5 to 8, so collisions actually happen. Spawn
  interval tuned so the board stays sparse. The target is a typical 2–4
  packets on screen.
- **Tail:** a short fading tail (~5 cells, as today) that follows the
  packet's *actual path*, including around a lane-change corner. Implemented
  with a small fixed-size ring buffer of recent head positions per packet, so
  there is no heap allocation.

### Lane change
- Each packet has about a 40% chance of exactly one vertical move. The
  column where it turns is chosen at spawn, somewhere in the middle 70% of its
  run, and the target lane is any other lane.
- While turning, the packet moves vertically at its current speed (same
  cells/second as horizontally), then resumes horizontal travel on the new
  lane. Horizontal and vertical speed are measured in canvas cells, so a turn
  looks like the same packet turning a corner.

### Collisions
- A good and a bad packet collide when their heads meet. That covers
  occupying the same position *and* crossing between frames: head-on packets
  close at the sum of their speeds and can pass through each other within one
  tick, so detection checks whether their paths crossed during the tick,
  not just where they ended up.
- Good–good and bad–bad never collide; they pass through each other.
- On collision, both packets end immediately (tails fade quickly rather than
  vanishing). A **small explosion** plays at the collision point: about 6–10
  short-lived sparks flying outward, half in each packet's colour, lasting
  about 0.4s. Sparks are additive, so where the two colours overlap they mix.
  The burst stays small, a couple of keys across, in keeping with the
  low-distraction intent.
- Spark storage is a fixed-size pool; when it is full, new sparks are dropped.
- **Soundbar:** a collision also paints a brief, dim, derived flash into the bar
  strip (`y < 0.25`) at the collision's column, in the mixed colour. This
  follows the Fireworks precedent: the bar can't see keyboard-level detail, so
  it gets a derived signal. Keep it subtle.

### Unchanged
Static base pattern, keypress `reaction()` (node energising), 30 Hz tick,
accent colour.

### Testability
Collision detection (paths crossing within a tick, on the same or turning
lanes) should be a pure helper that can be unit-tested with hand-built packet
states.

---

## 3. Seasonal profiles

Both are new `IEffect`s in `src/core/effects/`, registered in `profiles.cpp`
under Seasonal, and exported via `all.hpp`. Both are animated, 30 Hz.

### 3a. Snowfall (`snowfall`, label "Snowfall")

A calm winter night. The calmest of the seasonal profiles.

- **Flakes:** a fixed pool of flakes falling through the whole canvas at
  varied speeds (slow; a flake crosses the keyboard in several seconds), with
  gentle sinusoidal horizontal sway per flake. Flakes are soft white with a
  very slight cool tint, and *at least one key wide* (~1.3 cells) on the
  keyboard so point sampling shows a flake rather than a smear (Fireworks
  lesson). Density stays sparse enough that individual flakes read as such.
- **Snowbank:** flakes that reach the keyboard's bottom row add to a
  per-column snow depth that renders as a soft white glow along the bottom
  row(s). Depth slowly melts, so the bank reaches a gentle equilibrium
  instead of filling the keyboard. Cap the depth at about the bottom key row.
- **Sky:** a very dim deep-blue base. The soundbar strip carries a cold
  moonlight glow (pale blue-white, soft, slowly varying across its width).
- **Keypress:** knocks a small puff of snow loose at the key: 3–5 flakes
  spawn at the key's position with a little upward and outward velocity, then
  fall normally. Plus a small cool `reaction()` glow so every press is
  acknowledged.
- **Sleigh (rare event):** on average every 4–6 minutes (randomised), a
  sleigh crosses left to right along the **top keyboard row**: a short
  train of dots, warm bright for the sleigh with a tiny trail of sparkle,
  preceded by a few small dots for reindeer, the lead one red. It takes about
  6–8s to cross. The soundbar gets a derived warm streak travelling across
  its strip in step with the sleigh's column (horizontal position is the bar's
  one real capability). It runs only in the ambient layer; no input triggers it.
  *(Builder's call: exact dot counts and colours, judged on the preview window.)*
- **Mouse:** inherits the sky/snow tint by sampling; no special handling.

### 3b. Christmas lights (`xmaslights`, label "Christmas lights")

Classic strands of multicolour bulbs strung across the keyboard.

- **Strands:** bulbs sit on 3 strands, alternate key rows, at about every
  second key, staggered between strands so bulbs don't stack in columns. Each
  bulb is at least a key wide so it reads as one bulb. Positions are fixed and
  deterministic.
- **Colours:** classic C9 set, cycling red, green, blue, amber and warm white
  along each strand, at full saturation (additive-whitening lesson). A very
  dim wire glow between bulbs is optional; builder's call based on how it
  looks.
- **Animation:** bulbs glow steadily with slow, independent, shallow twinkle,
  each at its own phase. Occasionally (every ~30–60s) a gentle chase runs
  along one strand: a brightness wave travelling across it once. Never
  blinking hard. This is a work profile.
- **Keypress:** the bulb nearest the key flares bright and settles back over
  about 0.5s; plus a small warm `reaction()` glow.
- **Soundbar:** a warm, cosy amber "window glow", slowly breathing, with a
  faint hint of the bulb colours drifting across it. Derived rather than
  sampled from the bulbs, since the bulbs aren't in its region.
- **Mouse:** a warm tint.

---

## Approaches considered

**Pinning interaction:**
- A: each profile is its own submenu (Activate / Pin). The most literal, but
  it costs an extra hover on every switch.
- B: one visible Pin/Unpin item acting on the active profile. Easy to find,
  but you must switch to a profile before you can pin it.
- **C (chosen): B plus right-click on any profile item to toggle its pin.**
  Easy to find and fast; the right-click is a bonus nobody needs to know about.

**Circuit lanes:** keeping 12 single-row tracks was rejected because a third
of the tracks are invisible on the keyboard and the rest blur between key rows.

**Collision colours:** averaging the two colours gives mud, and pure additive
gives white. Sparks in both colours that mix only where they overlap keep both
hues legible.

**Holiday profiles:** chosen from seven candidates (Snowfall, Christmas lights,
Aurora, Yule log, Christmas tree, Santa's sleigh, Menorah). Snowfall and
lights were picked because they play to the keyboard's crisp pixels and stay
calm. The sleigh folds into Snowfall as a rare event rather than standing
alone.

## Non-goals
- No date-based or automatic switching to Seasonal profiles. Switching stays
  manual (CLAUDE.md).
- No config-file schema for categories or pins. Categories are code, and pins
  are UI state.
- No changes to the reaction/blend system, devices, or engine tick.

## Left to the builder
Exact tuning constants (spawn rates, speeds, brightness, colours within the
stated bands), judged on real hardware and the preview window; whether the
menu stays open after a right-click pin toggle; and effectstat sanity checks
that the new profiles sit in the calm range alongside Circuit and Snowfall's
peers.

## Docs to update when done
CLAUDE.md "The profiles" list: add categories, Circuit v2 notes, Snowfall,
Christmas lights, and the pinning behaviour.
