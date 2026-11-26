# Menu categories & pins, Circuit v2, holiday profiles — Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Group tray profiles into categories with up to 5 pinned favourites, rework Circuit traces into lane-based packets with bad packets and collisions, and add Snowfall and Christmas lights profiles.

**Architecture:** Pin-list rules live in a pure `occam_core` class (`PinList`) so they unit-test without Windows. `AppState` gains a pure `serialize`/`parse` pair and the `pinned` array. The tray menu is rebuilt from a `category` field on `Profile`. Effects stay self-contained `IEffect`s in `src/core/effects/`. Each one exposes a few read-only accessors purely so tests can observe its state.

**Tech Stack:** C++20, Win32, CMake + Ninja Multi-Config (preset `msvc-x64`), the project's own macro test harness in `tests/test_main.cpp`.

**Spec:** `docs/superpowers/specs/2026-11-26-menu-circuit-holiday-design.md`. Read it alongside this plan; it holds the visual and behavioural intent this plan doesn't repeat.

## Global Constraints

- No per-frame heap allocation in any `render()` or `onInput()`. Pools are fixed-size arrays sized in the header.
- Pins: max **5**, stored per-user in `%APPDATA%\occam\state.json` as `"pinned": [ids...]` in pin order. Never in `config.json`.
- Profile ids are unchanged. `profiles()` keeps its existing order; `snowfall` then `xmaslights` are appended after `fireworks`.
- Categories: Off and Focus `None`. **Tech**: circuit, life, vaporwave, pong, pong_v. **Organic**: plasma, metaballs, fire. **Seasonal**: fireworks, snowfall, xmaslights.
- Right-click on a profile menu item toggles its pin and never selects it. `TrackPopupMenu` no longer passes `TPM_RIGHTBUTTON`.
- Additive particle colours stay near full saturation (CLAUDE.md, "Additive drawing whitens colour").
- Any star, flake or bulb meant to read on the keyboard must be at least one key wide (~1.3 canvas cells).
- Canvas is 32x12. Keyboard samples `y ∈ [0.35, 1.0]` of canvas height (`kKeyboardTop` in `src/core/layout.hpp`), the soundbar `y ∈ [0, 0.25]` as a horizontal wash, the mouse `[0.55..1, 0.55..1]`.
- Both new effects and Circuit: animated, `preferredTickHz() == 30`.

**Build & test commands** (from a plain shell at the repo root):
- Build: `scripts\build.cmd Debug`, which prints `[build] OK - Debug`.
- Unit tests: `build\msvc-x64\bin\Debug\occam_tests.exe`, which ends with `N checks, 0 failure(s)` and exit code 0.
- Effect stats: `build\msvc-x64\bin\Debug\occam.exe effectstat 60`.
- Live check: `build\msvc-x64\bin\Debug\occam.exe --profile <id>`, then open the preview window from the tray. Stop the installed instance first (single-instance mutex): `schtasks /End /TN occam` or Exit from its tray menu.

## Review Focus

1. **Selecting a profile must not wipe the pins, and pinning must not lose the selected profile.** Today `selectProfile` writes a fresh `AppState` containing only `profileId`. Both writes go through one `TrayApp::saveState()`. Test in Task 2 (round trip keeps both fields).
2. **A hand-edited `state.json`** with unknown ids, duplicates, non-string entries or more than 5 pins loads as a clean list and never crashes. Tests in Task 1 (`PinList::fromIds`) and Task 2 (`AppState::parse`).
3. **A frame hitch** (large `dt`, e.g. 0.25s after the machine stalls) must not let a head-on good/bad pair pass through each other uncollided. Test in Task 4 (`headsCollide` swap case) and Task 5 (long-dt render).
4. **Running for hours:** Snowfall's bank stays capped and every pool stays bounded. Tests in Tasks 5–7 simulate 30 minutes at 30 Hz.
5. **Key mashing** (dozens of keypresses in one frame) must not overflow fixed pools or produce NaN. Tests in Tasks 5–7.

---

### Task 1: PinList (pure pin rules)

**Files:**
- Create: `src/core/pins.hpp`, `src/core/pins.cpp`
- Modify: `src/core/CMakeLists.txt` (add both to `occam_core` sources)
- Test: `tests/test_main.cpp` (new `testPins()`, called from `main`)

**Interfaces:**
- Produces:
  ```cpp
  namespace occam {
  inline constexpr std::size_t kMaxPins = 5;
  class PinList {
  public:
      enum class Toggle { Pinned, Unpinned, Full };
      /// Drops ids failing isKnown, removes duplicates (first wins), truncates to kMaxPins.
      static PinList fromIds(const std::vector<std::string>& ids,
                             const std::function<bool(const std::string&)>& isKnown);
      bool contains(const std::string& id) const;
      bool full() const;                       // size() == kMaxPins
      Toggle toggle(const std::string& id);    // Full => list unchanged
      const std::vector<std::string>& ids() const;
  };
  }
  ```

- [ ] **Step 1: Write the failing test `testPins()`**

```cpp
void testPins()
{
    section("pins");
    auto known = [](const std::string& id) { return id != "gone"; };

    occam::PinList pins = occam::PinList::fromIds(
        {"fire", "gone", "fire", "plasma", "a", "b", "c", "d"}, known);
    check(pins.ids().size() == 5, "fromIds truncates to 5");
    check(pins.ids()[0] == "fire" && pins.ids()[1] == "plasma", "keeps first-seen order");
    check(!pins.contains("gone"), "drops unknown ids");
    check(pins.full(), "five is full");

    check(pins.toggle("zzz") == occam::PinList::Toggle::Full, "sixth pin refused");
    check(!pins.contains("zzz") && pins.ids().size() == 5, "refusal leaves list unchanged");
    check(pins.toggle("plasma") == occam::PinList::Toggle::Unpinned, "toggle unpins");
    check(!pins.full(), "no longer full");
    check(pins.toggle("zzz") == occam::PinList::Toggle::Pinned, "now pins");
    check(pins.ids().back() == "zzz", "new pins append");

    occam::PinList empty = occam::PinList::fromIds({}, known);
    check(empty.ids().empty() && !empty.full(), "empty list");
}
```

- [ ] **Step 2: Run `scripts\build.cmd Debug`.** Expected: compile failure, `core/pins.hpp` not found.
- [ ] **Step 3: Implement `PinList` in `src/core/pins.{hpp,cpp}`.** Include `pins.hpp` in the test file.
- [ ] **Step 4: Build and run `occam_tests.exe`.** Expected: `0 failure(s)`.
- [ ] **Step 5: Commit.** `git commit -m "Add PinList: the rules for pinned favourites"`

---

### Task 2: Persist pins, add profile categories and the new profile slots

**Files:**
- Modify: `src/app/app_state.hpp`, `src/app/app_state.cpp`
- Modify: `src/app/profiles.hpp`, `src/app/profiles.cpp`
- Modify: `tests/CMakeLists.txt` (compile `${PROJECT_SOURCE_DIR}/src/app/app_state.cpp` into `occam_tests`; add `src` include dir if not already inherited)
- Test: `tests/test_main.cpp` (new `testAppState()`)

**Interfaces:**
- Consumes: nothing from Task 1. `TrayApp` will combine the two in Task 3.
- Produces:
  ```cpp
  // app_state.hpp
  class AppState {
  public:
      static std::string path();
      static AppState load();                         // reads file, delegates to parse
      static AppState parse(const std::string& text); // malformed => defaults
      std::string serialize() const;                  // the exact file body
      bool save() const;                              // writes serialize()
      std::string profileId;
      std::vector<std::string> pinned;                // raw, unsanitised; caller sanitises
  };
  // profiles.hpp
  enum class Category { None, Tech, Organic, Seasonal };
  const char* categoryLabel(Category c);              // "Tech", "Organic", "Seasonal"; "" for None
  struct Profile { const char* id; const char* label; Category category;
                   std::function<std::unique_ptr<IEffect>()> create; };
  ```

- [ ] **Step 1: Write the failing test `testAppState()`**

```cpp
void testAppState()
{
    section("app state");
    occam::AppState s;
    s.profileId = "plasma";
    s.pinned = {"fire", "plasma"};
    occam::AppState r = occam::AppState::parse(s.serialize());
    check(r.profileId == "plasma", "round trip keeps the profile");
    check(r.pinned == std::vector<std::string>{"fire", "plasma"}, "round trip keeps pins in order");

    occam::AppState old = occam::AppState::parse("{\n    \"profile\": \"fire\"\n}\n");
    check(old.profileId == "fire" && old.pinned.empty(), "pre-pin state files still load");

    occam::AppState mixed = occam::AppState::parse(
        "{\"profile\":\"x\",\"pinned\":[\"a\",3,null,\"b\"]}");
    check(mixed.pinned == std::vector<std::string>{"a", "b"}, "non-string pins are skipped");

    check(occam::AppState::parse("not json").profileId.empty(), "garbage yields defaults");
}
```

- [ ] **Step 2: Build.** Expected: compile failure, no `AppState::parse`.
- [ ] **Step 3: Implement `parse`/`serialize` and the `pinned` field.** `load()` reads the file and calls `parse`; `save()` writes `serialize()`. The output stays hand-formatted as today, adding a `"pinned": [...]` line.
- [ ] **Step 4: Add `Category` to `Profile`.** Assign every existing entry per Global Constraints. Don't append Snowfall and Christmas lights here; Tasks 6 and 7 add them with their effects. Fix any other `Profile{...}` aggregate initialisers the compiler flags.
- [ ] **Step 5: Build and run tests.** Expected: `0 failure(s)`.
- [ ] **Step 6: Commit.** `git commit -m "Persist pinned profiles and give profiles a category"`

---

### Task 3: Tray menu, with categories, pinned block and pin toggling

**Files:**
- Modify: `src/app/tray.hpp`, `src/app/tray.cpp`

**Interfaces:**
- Consumes: `PinList` (Task 1), `AppState::pinned` / `Category` / `categoryLabel` (Task 2).
- Produces (`TrayApp` private): `PinList pins_;`, `void saveState() const;`, `void togglePin(std::size_t profileIndex);`, `void showBalloon(const wchar_t* text, DWORD flags);` (factor the existing `WM_RESTART_DONE` balloon code into this), and `constexpr UINT kMenuPinToggle = 904;`.

Decisions this task must follow (layout, labels and states are in the spec, section 1):
- `initialise` loads `AppState::load().pinned` into `pins_` via `PinList::fromIds` with `isKnown = profileIndex-id-exists`. Add a `bool hasProfile(const char* id)` to `profiles.hpp` if needed, because `profileIndex` returns 0 for unknown ids.
- `selectProfile` and `togglePin` both persist only via `saveState()`, which writes `profileId` **and** `pins_.ids()`.
- Build items with `InsertMenuItemW` and set `hbmpItem` in the same call, by position. A profile can appear twice (pinned block and its category) with the same command id `kMenuBase + i`, so `SetMenuItemInfoW(..., FALSE)` by command would only reach the first.
- Category submenu items: `MF_POPUP`. Check the one that contains the active profile with `MF_CHECKED`; category items carry no swatch, so the check is visible.
- Pin item: `Pin "<label>"`, `Unpin "<label>"`, or greyed `Pin "<label>" (5 max)`. Command `kMenuPinToggle` → `togglePin(activeProfile_)`.
- Right-click: drop `TPM_RIGHTBUTTON`. Handle `WM_MENURBUTTONUP` in `handleMessage`: `wparam` = item position, `lparam` = `HMENU`. `GetMenuItemID` gives the command; if it is in `[kMenuBase, kMenuBase + profiles().size())`, call `togglePin`, then `EndMenu()`. `Toggle::Full` → `showBalloon(L"Favourites are full (5). Unpin one first.", NIIF_INFO)`. If `WM_MENURBUTTONUP` doesn't arrive without `TPM_RECURSE`, add `TPM_RECURSE`.
- Pinned block in pin order; its separator is omitted when there are no pins.

- [ ] **Step 1: Implement the above.**
- [ ] **Step 2: Build and run unit tests.** Expected: `[build] OK - Debug`, `0 failure(s)`.
- [ ] **Step 3: Manual check.** Run `occam.exe` (stop the installed instance first) and confirm every item:
  - categories show the right profiles in order; the category holding the active profile is checked
  - left-click selects from a category and from the pinned block
  - the Pin item pins and unpins the active profile, and its label follows
  - right-click on a category entry pins it **without** switching profile; right-click on a pinned entry unpins it
  - a 6th pin via right-click shows the balloon, and via the Pin item is greyed with "(5 max)"
  - Exit and relaunch: pins and active profile both restored; `%APPDATA%\occam\state.json` shows both
  - select another profile, reopen the menu: pins still present (Review Focus 1)
- [ ] **Step 4: Commit.** `git commit -m "Group the tray menu into categories, with pinned favourites"`

---

### Task 4: Circuit geometry helpers

**Files:**
- Modify: `src/core/effects/circuit.hpp`, `src/core/effects/circuit.cpp`
- Test: `tests/test_main.cpp` (new `testCircuitGeometry()`)

**Interfaces:**
- Produces (namespace `occam::circuit`, declared in `circuit.hpp`):
  ```cpp
  inline constexpr int kLaneCount = 6;
  /// Lane centre in canvas cells: (kKeyboardTop + (lane + 0.5) / 6 * (1 - kKeyboardTop)) * canvasHeight.
  float laneCenterY(int lane, float canvasHeight);
  /// Head positions in canvas cells at the start (a0,b0) and end (a1,b1) of one tick.
  /// True if the two heads came within `radius` cells at any moment of the tick,
  /// assuming each moves linearly: closest approach of the relative motion.
  struct Vec2 { float x, y; };
  bool headsCollide(Vec2 a0, Vec2 a1, Vec2 b0, Vec2 b1, float radius = 0.6f);
  ```

- [ ] **Step 1: Write the failing test `testCircuitGeometry()`**

```cpp
void testCircuitGeometry()
{
    section("circuit geometry");
    using namespace occam::circuit;
    checkNear(laneCenterY(0, 12.0f), 4.85f, "lane 0 sits on the top key row", 0.01f);
    checkNear(laneCenterY(5, 12.0f), 11.35f, "lane 5 sits on the bottom key row", 0.01f);

    // Head-on swap within one tick: neither endpoint is close, the paths cross.
    check(headsCollide({10, 6}, {14, 6}, {14, 6}, {10, 6}), "head-on swap collides");
    check(headsCollide({10, 6}, {10.3f, 6}, {10.5f, 6}, {10.4f, 6}), "adjacent heads collide");
    check(!headsCollide({10, 4.85f}, {14, 4.85f}, {14, 6.15f}, {10, 6.15f}),
          "neighbouring lanes pass");
    check(headsCollide({12, 4}, {12, 8}, {14, 6}, {10, 6}), "a turning packet crossing a lane collides");
    check(!headsCollide({0, 6}, {1, 6}, {20, 6}, {19, 6}), "far apart does not");
}
```

- [ ] **Step 2: Build.** Expected: compile failure, no `laneCenterY`.
- [ ] **Step 3: Implement both helpers.** Use `kKeyboardTop` from `core/layout.hpp`.
- [ ] **Step 4: Build and run tests.** Expected: `0 failure(s)`.
- [ ] **Step 5: Commit.** `git commit -m "Add Circuit lane and collision geometry"`

---

### Task 5: Circuit v2 effect

**Files:**
- Modify: `src/core/effects/circuit.hpp`, `src/core/effects/circuit.cpp`
- Test: `tests/test_main.cpp` (new `testCircuitEffect()`)

**Interfaces:**
- Consumes: `circuit::laneCenterY`, `circuit::headsCollide`, `kLaneCount` (Task 4).
- Produces (public on `CircuitEffect`, test observation only): `int livePackets() const; int liveBadPackets() const; int collisions() const;` (`collisions` = total since construction). Also an optional constructor `explicit CircuitEffect(unsigned seed = 0x9E3779B9u)` so tests are deterministic.

Values pinned by the spec (section 2). Everything else is tuning:
- 6 lanes via `laneCenterY`. The static PCB base is unchanged.
- Live cap **8**. Bad packets at most **2**, about **1 in 5** spawns. Good packets enter left moving right, hue **0.40–0.55**; bad packets enter right moving left, hue **0.97–0.05** (wrap). High saturation, via `fromHsv`.
- Speed: per-packet base spread kept but tightened, plus run-time drift of **±~15%**.
- Lane change: **~40%** of packets. Turn column chosen at spawn within the middle **70%** of the run; target is any other lane; vertical speed equals horizontal speed in cells/s; one turn max.
- Tail **~5 cells** following the actual path: a fixed ring buffer of recent head positions per packet.
- Collision: good vs bad only, via `headsCollide` on each pair's start and end head positions for the tick. Both end; tails fade quickly. Spark pool fixed at **32**; each collision emits **6–10** sparks, half per colour, life **~0.4s**, additive.
- Bar: a dim derived flash at the collision column painted into canvas `y < 0.25 * height`.
- `reaction()`, `accent()` and `preferredTickHz()` are unchanged.

- [ ] **Step 1: Write the failing test `testCircuitEffect()`**

```cpp
void testCircuitEffect()
{
    section("circuit effect");
    occam::Canvas canvas(32, 12);
    occam::CircuitEffect fx{1234u};
    const float dt = 1.0f / 30.0f;
    int maxLive = 0, maxBad = 0;
    for (int i = 0; i < 30 * 60 * 30; ++i)   // 30 simulated minutes
    {
        canvas.clear();
        fx.render(canvas, i * dt, dt);
        maxLive = std::max(maxLive, fx.livePackets());
        maxBad = std::max(maxBad, fx.liveBadPackets());
    }
    check(maxLive <= 8, "never more than 8 packets");
    check(maxBad <= 2, "never more than 2 bad packets");
    check(maxBad >= 1, "bad packets do appear");
    check(fx.collisions() > 0, "collisions happen over half an hour");
    check(allFinite(canvas), "canvas stays finite");

    // Frame hitch: one huge dt must not explode or leave NaN.
    fx.render(canvas, 0.0f, 0.25f);
    fx.render(canvas, 0.0f, 5.0f);
    check(allFinite(canvas), "large dt stays finite");
}
```

Add a helper `bool allFinite(const occam::Canvas&)` near the top of the test file: every texel channel is finite and in `[0, 1]`. Tasks 6–7 reuse it.

- [ ] **Step 2: Build.** Expected: compile failure, no `livePackets`.
- [ ] **Step 3: Rewrite `CircuitEffect`** to the values above. All pools are fixed arrays in the header.
- [ ] **Step 4: Build and run tests.** Expected: `0 failure(s)`. If `collisions() > 0` fails, raise the spawn rate before touching the test.
- [ ] **Step 5: Look at it.** Run `occam.exe effectstat 60` and confirm the `circuit` motion stays well below Fire and Fireworks. Then `occam.exe --profile circuit` with the preview window: packets sit on key rows, turns read as corners, collisions are small. Adjust tuning only.
- [ ] **Step 6: Commit.** `git commit -m "Circuit: lanes, coloured and bad packets, lane changes, collisions"`

---

### Task 6: Snowfall effect

**Files:**
- Create: `src/core/effects/snowfall.hpp`, `src/core/effects/snowfall.cpp`
- Modify: `src/core/CMakeLists.txt`, `src/core/effects/all.hpp`, `src/app/profiles.cpp` (append `{"snowfall", "Snowfall", Category::Seasonal, make<SnowfallEffect>()}` after fireworks)
- Test: `tests/test_main.cpp` (new `testSnowfall()`)

**Interfaces:**
- Produces:
  ```cpp
  class SnowfallEffect final : public IEffect {
  public:
      explicit SnowfallEffect(unsigned seed = 0x51A7E5u);
      const char* name() const override { return "snowfall"; }
      void render(Canvas&, float t, float dt) override;
      void onInput(const InputEvent&) override;
      int preferredTickHz() const override { return 30; }
      Rgb accent() const override;           // pale icy blue, e.g. {170, 210, 255}
      Reaction reaction() const override;    // small cool glow, Add
      // test observation
      int liveFlakes() const;
      float maxBankDepth() const;            // in canvas cells
      bool sleighActive() const;
      void startSleigh();                    // test hook; the same path the timer uses
  };
  ```

Values pinned by the spec (section 3a):
- Flake pool fixed (**48** suggested). Flakes are ≥ **1.3 cells** wide, slow, with per-flake sway, white with a slight cool tint.
- Bank: per-column depth along the keyboard's bottom row, fed by landing flakes. Slow melt; capped at **one key row (~1.3 cells)**.
- Sky: very dim deep blue. The soundbar strip carries a soft cold moonlight that varies slowly across its width.
- Keypress: **3–5** flakes spawned at the event position with a little upward/outward velocity, dropped silently when the pool is full.
- Sleigh: random interval **4–6 min**; crosses left to right along the top keyboard row in **6–8s**. Lead reindeer red, warm bright sleigh with a sparkle trail. A matching warm streak travels across the bar strip at the sleigh's column.

- [ ] **Step 1: Write the failing test `testSnowfall()`**

```cpp
void testSnowfall()
{
    section("snowfall");
    occam::Canvas canvas(32, 12);
    occam::SnowfallEffect fx{42u};
    const float dt = 1.0f / 30.0f;
    for (int i = 0; i < 30 * 60 * 30; ++i)
    {
        canvas.clear();
        fx.render(canvas, i * dt, dt);
    }
    check(fx.maxBankDepth() > 0.0f, "snow accumulates");
    check(fx.maxBankDepth() <= 1.35f, "bank is capped at about a key row");
    check(allFinite(canvas), "canvas stays finite");

    const int before = fx.liveFlakes();
    fx.onInput(occam::InputEvent{0.5f, 0.8f});
    check(fx.liveFlakes() > before || before >= 40, "a keypress knocks snow loose");
    for (int k = 0; k < 100; ++k)
        fx.onInput(occam::InputEvent{0.1f * (k % 10), 0.9f});
    fx.render(canvas, 0.0f, dt);
    check(allFinite(canvas), "key mashing stays finite");

    fx.startSleigh();
    check(fx.sleighActive(), "sleigh starts");
    for (int i = 0; i < 30 * 10; ++i)
        fx.render(canvas, 0.0f, dt);
    check(!fx.sleighActive(), "sleigh finishes within 10s");
}
```

Note: `InputEvent{x, y}` coordinates are normalised canvas `0..1`, as used by the existing effects; check `fireworks.cpp onInput` to confirm.

- [ ] **Step 2: Build.** Expected: compile failure, no `snowfall.hpp`.
- [ ] **Step 3: Implement `SnowfallEffect`** and register it (CMake, `all.hpp`, `profiles.cpp`).
- [ ] **Step 4: Build and run tests.** Expected: `0 failure(s)`.
- [ ] **Step 5: Look at it.** `effectstat 60`: snowfall motion should sit in the calm range, near Circuit. Then `--profile snowfall` with the preview: flakes read individually on the keyboard, the bank looks soft, keypresses puff. To see the sleigh, temporarily shorten its interval, then revert.
- [ ] **Step 6: Commit.** `git commit -m "Add Snowfall, with a sleigh now and then"`

---

### Task 7: Christmas lights effect

**Files:**
- Create: `src/core/effects/xmaslights.hpp`, `src/core/effects/xmaslights.cpp`
- Modify: `src/core/CMakeLists.txt`, `src/core/effects/all.hpp`, `src/app/profiles.cpp` (append `{"xmaslights", "Christmas lights", Category::Seasonal, make<ChristmasLightsEffect>()}` after snowfall)
- Test: `tests/test_main.cpp` (new `testChristmasLights()`)

**Interfaces:**
- Produces:
  ```cpp
  class ChristmasLightsEffect final : public IEffect {
  public:
      explicit ChristmasLightsEffect(unsigned seed = 0xC9C9C9u);
      const char* name() const override { return "xmaslights"; }
      void render(Canvas&, float t, float dt) override;
      void onInput(const InputEvent&) override;
      int preferredTickHz() const override { return 30; }
      Rgb accent() const override;           // warm red, e.g. {230, 40, 40}
      Reaction reaction() const override;    // small warm glow, Add
      // test observation
      int bulbCount() const;
      Vec2f bulbPosition(int i) const;       // canvas cells; define `struct Vec2f { float x, y; };` in the header
      float bulbFlare(int i) const;          // 0 = resting, 1 = full flare
  };
  ```

Values pinned by the spec (section 3b):
- **3 strands** on alternating key rows (key rows 0, 2, 4 via the same lane formula as Circuit, `circuit::laneCenterY`), a bulb about **every second key**, staggered between strands. Bulbs ≥ **1.3 cells** wide; positions fixed and deterministic.
- Colour cycle along each strand: red, green, blue, amber, warm white, at full saturation.
- Slow, shallow, independent twinkle. A chase along one strand every **30–60s**: one brightness wave, once. No hard blinking.
- Keypress: the nearest bulb flares to 1 and decays over **~0.5s**.
- Soundbar: a derived warm amber window glow, slowly breathing, with faint drifting bulb hues. The mouse gets a warm tint.

- [ ] **Step 1: Write the failing test `testChristmasLights()`**

```cpp
void testChristmasLights()
{
    section("christmas lights");
    occam::Canvas canvas(32, 12);
    occam::ChristmasLightsEffect fx{7u};
    check(fx.bulbCount() >= 18 && fx.bulbCount() <= 40, "a plausible number of bulbs");

    float minGap = 1e9f;
    for (int i = 0; i < fx.bulbCount(); ++i)
        for (int j = i + 1; j < fx.bulbCount(); ++j)
        {
            auto a = fx.bulbPosition(i), b = fx.bulbPosition(j);
            minGap = std::min(minGap, std::hypot(a.x - b.x, a.y - b.y));
        }
    check(minGap >= 1.3f, "bulbs at least a key apart");

    const auto p = fx.bulbPosition(3);
    fx.onInput(occam::InputEvent{p.x / 32.0f, p.y / 12.0f});
    check(fx.bulbFlare(3) > 0.9f, "the nearest bulb flares");
    const float dt = 1.0f / 30.0f;
    for (int i = 0; i < 30; ++i)
        fx.render(canvas, i * dt, dt);
    check(fx.bulbFlare(3) < 0.1f, "and settles within a second");

    for (int i = 0; i < 30 * 60 * 30; ++i)
    {
        canvas.clear();
        fx.render(canvas, i * dt, dt);
    }
    for (int k = 0; k < 100; ++k)
        fx.onInput(occam::InputEvent{0.01f * k, 0.7f});
    fx.render(canvas, 0.0f, dt);
    check(allFinite(canvas), "long run and key mashing stay finite");
}
```

- [ ] **Step 2: Build.** Expected: compile failure, no `xmaslights.hpp`.
- [ ] **Step 3: Implement `ChristmasLightsEffect`** and register it.
- [ ] **Step 4: Build and run tests.** Expected: `0 failure(s)`.
- [ ] **Step 5: Look at it.** `effectstat 60`: calm motion, and a high `sat` (bulbs must not whiten). Then `--profile xmaslights` with the preview: each bulb reads as one bulb, with distinct colours, and the chase is gentle.
- [ ] **Step 6: Commit.** `git commit -m "Add Christmas lights"`

---

### Task 8: Document it

**Files:**
- Modify: `CLAUDE.md` (Phase 2 design, "The profiles" and the interaction paragraph)

- [ ] **Step 1: Update CLAUDE.md.** Cover: the categories and that Off/Focus stay top level; pinning (5 max, `state.json`, right-click toggles and never selects, and why: the accepted trade-off); the Circuit v2 description (6 lanes on key rows, and why: a third of the old tracks were invisible to the keyboard; good/bad packets; collisions; the bar flash); new entries for Snowfall (bank cap, rare sleigh with a derived bar streak) and Christmas lights. Add Pong to the list if it is still missing. Record any tuning lesson learned during Tasks 5–7 in the same style as the existing profile notes.
- [ ] **Step 2: Commit.** `git commit -m "Document categories, pins, Circuit v2 and the holiday profiles"`
