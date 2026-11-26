// Unit tests for the pure logic: JSON parsing, config parsing, canvas geometry,
// and keypress admission. No hardware, no OpenRGB, no devices.
//
// Every serious bug this project had was an integration bug, which is why the
// hardware-driven modes in the app exist and matter more than this file. But
// these three pieces are pure, easy to get subtly wrong, and were previously
// only exercised by accident -- json::parse shipped a real defect (a UTF-8 BOM
// made it reject the file) that a five-line test would have caught immediately.
//
// Deliberately no test framework: a handful of macros keeps this dependency-free
// like the rest of the project, and the output is legible without one.

#include <algorithm>
#include <cmath>
#include <memory>
#include <cstdio>
#include <string>

#include <vector>

#include "app/app_state.hpp"
#include "core/canvas.hpp"
#include "core/config.hpp"
#include "core/effects/all.hpp"
#include "core/engine.hpp"
#include "core/json.hpp"
#include "core/pins.hpp"

namespace {

int gChecks = 0;
int gFailures = 0;
const char* gSection = "";

void section(const char* name)
{
    gSection = name;
    std::printf("\n%s\n", name);
}

void check(bool condition, const char* what)
{
    ++gChecks;
    if (condition)
        return;
    ++gFailures;
    std::printf("  FAIL  %s :: %s\n", gSection, what);
}

void checkNear(float actual, float expected, const char* what,
               float tolerance = 1e-4f)
{
    ++gChecks;
    if (std::fabs(actual - expected) <= tolerance)
        return;
    ++gFailures;
    std::printf("  FAIL  %s :: %s (expected %.4f, got %.4f)\n",
                gSection, what, expected, actual);
}

/// Every channel finite and within [0, 1]. An effect that leaks NaN or
/// overflows produces garbage frames rather than failing loudly.
bool allFinite(const occam::Canvas& canvas)
{
    for (std::size_t y = 0; y < canvas.height(); ++y)
        for (std::size_t x = 0; x < canvas.width(); ++x)
        {
            const occam::Texel& t = canvas.at(x, y);
            for (float c : {t.r, t.g, t.b})
                if (!std::isfinite(c) || c < 0.0f || c > 1.0f)
                    return false;
        }
    return true;
}

// --------------------------------------------------------------------- json

void testJson()
{
    section("json");

    using occam::json::Value;
    Value root;
    std::string error;

    check(occam::json::parse(R"({"a": 1, "b": "two"})", root, error),
          "parses a flat object");
    check(root["a"].asNumber() == 1.0, "reads a number");
    check(root["b"].asString() == "two", "reads a string");
    check(root["missing"].isNull(), "absent key yields null");

    // The bug that actually shipped: Notepad and PowerShell's utf8 encoding both
    // prepend a BOM, and the config file is meant to be hand-edited.
    check(occam::json::parse("\xEF\xBB\xBF{\"a\": 1}", root, error),
          "skips a UTF-8 BOM");
    check(root["a"].asNumber() == 1.0, "reads past a BOM correctly");

    check(occam::json::parse("// leading comment\n{\"a\": true}", root, error),
          "accepts // comments");
    check(root["a"].asBool(), "reads a bool");

    check(occam::json::parse(R"({"n": [1, 2, 3]})", root, error),
          "parses an array");
    check(root["n"].items().size() == 3, "array length");
    check(root["n"].items()[2].asNumber() == 3.0, "array element");

    check(occam::json::parse(R"({"s": "a\"b\\c\nd"})", root, error),
          "parses escapes");
    check(root["s"].asString() == "a\"b\\c\nd", "unescapes correctly");

    check(occam::json::parse(R"({"deep": {"inner": {"x": -2.5}}})", root, error),
          "parses nesting");
    checkNear(static_cast<float>(root["deep"]["inner"]["x"].asNumber()), -2.5f,
              "negative fractional number");

    // Failures must be reported, not silently tolerated.
    check(!occam::json::parse("{\"a\": 1", root, error), "rejects truncation");
    check(!error.empty(), "reports an error message");
    check(!occam::json::parse("{} trailing", root, error),
          "rejects trailing content");
    check(!occam::json::parse("{\"a\" 1}", root, error),
          "rejects a missing colon");
    check(!occam::json::parse("", root, error), "rejects empty input");
    check(occam::json::parse("{}", root, error) && root.isObject(),
          "accepts an empty object");
}

// ------------------------------------------------------------------- config

void testConfig()
{
    section("config");

    occam::Config config;
    std::string error;

    check(occam::parseConfig("{}", config, error), "empty config is valid");
    check(config.tickHz == 60, "tick_hz defaults to 60");
    check(config.devices.size() == 3, "three devices by default");
    check(config.openRgbHost == "127.0.0.1", "default host");
    check(config.openRgbPort == 6742, "default port");

    // Range validation, since a silly tick rate should fail loudly.
    check(!occam::parseConfig(R"({"tick_hz": 0})", config, error),
          "rejects tick_hz below range");
    check(!occam::parseConfig(R"({"tick_hz": 9999})", config, error),
          "rejects tick_hz above range");
    check(occam::parseConfig(R"({"tick_hz": 30})", config, error)
              && config.tickHz == 30,
          "accepts a valid tick_hz");

    check(occam::parseConfig(
              R"({"openrgb": {"host": "10.0.0.5", "port": 1234}})",
              config, error),
          "parses the openrgb endpoint");
    check(config.openRgbHost == "10.0.0.5", "reads host");
    check(config.openRgbPort == 1234, "reads port");

    // The merge rule that matters: naming one device must not disable the rest.
    check(occam::parseConfig(
              R"({"devices": {"ornata_v2": {"reactive": false}}})",
              config, error),
          "parses a partial device block");
    check(config.devices.size() == 3, "other devices survive a partial block");
    const occam::DeviceConfig* ornata = config.find("ornata_v2");
    const occam::DeviceConfig* basilisk = config.find("basilisk_v3");
    check(ornata != nullptr && !ornata->participation.reactive,
          "overrides the named device");
    check(ornata != nullptr && ornata->participation.ambient,
          "leaves unmentioned fields of that device alone");
    check(basilisk != nullptr && basilisk->participation.ambient,
          "leaves other devices at their defaults");

    check(occam::parseConfig(
              R"({"devices": {"newthing": {"ambient": true}}})", config, error),
          "accepts an unknown device id");
    check(config.devices.size() == 4, "unknown device is added, not rejected");

    check(!occam::parseConfig(R"({"devices": {"ornata_v2": 5}})", config, error),
          "rejects a device entry that is not an object");

    check(occam::parseConfig(
              R"({"devices": {"basilisk_v3": {"max_fps": 30, "brightness": 0.5}}})",
              config, error),
          "parses per-device limits");
    basilisk = config.find("basilisk_v3");
    check(basilisk != nullptr && basilisk->maxFps == 30, "reads max_fps");
    checkNear(basilisk != nullptr ? basilisk->brightness : 0.0f, 0.5f,
              "reads per-device brightness");

    check(config.find("nope") == nullptr, "find() returns null for unknown ids");
}

// ------------------------------------------------------------------- canvas

void testCanvas()
{
    section("canvas");

    occam::Canvas canvas(4, 2);
    canvas.clear(occam::Texel{0.0f, 0.0f, 0.0f, 1.0f});
    canvas.at(0, 0) = occam::Texel{1.0f, 0.0f, 0.0f, 1.0f};
    canvas.at(3, 1) = occam::Texel{0.0f, 0.0f, 1.0f, 1.0f};

    // Sampling a cell's exact centre must return that cell untouched, or every
    // Point-sampled keyboard key would be a blend of its neighbours.
    const occam::Texel centre = canvas.sample(1.0f / 8.0f, 1.0f / 4.0f);
    checkNear(centre.r, 1.0f, "sample at a cell centre is exact");
    checkNear(centre.b, 0.0f, "sample at a cell centre has no bleed");

    // Edges clamp rather than wrap or read out of bounds.
    const occam::Texel farCorner = canvas.sample(2.0f, 2.0f);
    checkNear(farCorner.b, 1.0f, "sampling past the edge clamps");
    const occam::Texel before = canvas.sample(-1.0f, -1.0f);
    checkNear(before.r, 1.0f, "sampling before the origin clamps");

    // A midpoint between two cells is their average.
    canvas.clear(occam::Texel{0.0f, 0.0f, 0.0f, 1.0f});
    canvas.at(0, 0) = occam::Texel{1.0f, 1.0f, 1.0f, 1.0f};
    canvas.at(1, 0) = occam::Texel{0.0f, 0.0f, 0.0f, 1.0f};
    const occam::Texel mid = canvas.sample(2.0f / 8.0f, 1.0f / 4.0f);
    checkNear(mid.r, 0.5f, "bilinear midpoint averages neighbours", 0.02f);

    // average() over the whole canvas: two lit cells of eight.
    canvas.clear(occam::Texel{0.0f, 0.0f, 0.0f, 1.0f});
    canvas.at(0, 0) = occam::Texel{1.0f, 0.0f, 0.0f, 1.0f};
    canvas.at(1, 0) = occam::Texel{1.0f, 0.0f, 0.0f, 1.0f};
    const occam::Texel whole = canvas.average(0.0f, 0.0f, 1.0f, 1.0f);
    checkNear(whole.r, 0.25f, "average over the full canvas");

    const occam::Texel topLeft = canvas.average(0.0f, 0.0f, 0.5f, 0.5f);
    checkNear(topLeft.r, 1.0f, "average over a lit sub-rectangle");

    // Reversed bounds must not read backwards or return nothing.
    const occam::Texel reversed = canvas.average(0.5f, 0.5f, 0.0f, 0.0f);
    checkNear(reversed.r, 1.0f, "average tolerates reversed bounds");

    section("blend");

    const occam::Texel dst{0.2f, 0.2f, 0.2f, 1.0f};
    const occam::Texel src{0.6f, 0.0f, 0.0f, 1.0f};

    checkNear(occam::blend(dst, src, occam::BlendMode::Overwrite, 1.0f).r, 0.6f,
              "Overwrite at full opacity replaces");
    checkNear(occam::blend(dst, src, occam::BlendMode::Overwrite, 0.0f).r, 0.2f,
              "Overwrite at zero opacity keeps the destination");
    checkNear(occam::blend(dst, src, occam::BlendMode::Add, 1.0f).r, 0.8f,
              "Add sums");
    checkNear(occam::blend(dst, src, occam::BlendMode::Max, 1.0f).r, 0.6f,
              "Max takes the brighter");
    checkNear(occam::blend(dst, src, occam::BlendMode::Max, 1.0f).g, 0.2f,
              "Max keeps the destination where it is brighter");
    checkNear(occam::blend(dst, src, occam::BlendMode::Alpha, 0.5f).r, 0.4f,
              "Alpha interpolates by opacity");

    // toRgb clamps rather than wrapping, which is what stops an additive effect
    // from turning white into black at the top of its range.
    const occam::Rgb clamped = occam::toRgb(occam::Texel{4.0f, -1.0f, 0.5f, 1.0f});
    check(clamped.r == 255, "toRgb clamps above one");
    check(clamped.g == 0, "toRgb clamps below zero");
    check(clamped.b == 128, "toRgb rounds mid-range");
}

/// Keypress admission: which raw key transitions become keypresses.
///
/// Pure logic despite living on Engine -- it touches no device. Worth testing
/// because the rule is invisible at the call site and its failure mode is
/// subtle: auto-repeat used to be forwarded, so a *held* key seeded Game of
/// Life continuously and would drain a rate-limited effect's whole budget. That
/// went unnoticed for the entire life of the reactive effects.
void testKeyInput()
{
    section("key input");

    occam::Engine engine{occam::Config{}};

    check(engine.postKey('A', true), "first press is a keypress");
    check(!engine.postKey('A', true), "auto-repeat of a held key is discarded");
    check(!engine.postKey('A', true), "and stays discarded however long it repeats");

    check(!engine.postKey('A', false), "a release is never itself a keypress");
    check(engine.postKey('A', true), "pressing again after release counts");

    // Held keys must not mask each other: typing while a modifier is down is
    // the ordinary case, not an edge case.
    check(engine.postKey('B', true), "a second key presses independently");
    check(!engine.postKey('B', true), "and repeats independently");
    check(!engine.postKey('A', true), "without disturbing the first key's state");

    // Virtual-key codes are masked to a byte for the held-state table, so a
    // value outside 0..255 must not index out of bounds or alias oddly.
    check(engine.postKey(0x100 | 'C', true), "an out-of-range code is accepted");
    check(!engine.postKey(0x100 | 'C', true), "and still deduplicates");
}

/// The preview window's snapshot: published only on request, and complete when
/// it is.
///
/// Worth testing because the contract is a threading one and therefore
/// invisible at the call site -- the render thread owns the canvas and every
/// device's last frame, and the window reads them from the UI thread. The
/// opt-in half matters just as much: an always-on snapshot would put a copy in
/// the animation hot path to serve a window that is usually closed.
void testSnapshot()
{
    section("snapshot");

    occam::Engine engine{occam::Config{}};
    engine.setEffect(std::make_unique<occam::PlasmaEffect>());

    occam::EngineSnapshot snapshot;
    check(!engine.copySnapshot(snapshot), "nothing published until enabled");

    engine.tick();
    check(!engine.copySnapshot(snapshot), "ticking alone does not publish");

    engine.setSnapshotEnabled(true);
    engine.tick();
    check(engine.copySnapshot(snapshot), "publishes once enabled");
    check(snapshot.canvas.width() > 1 && snapshot.canvas.height() > 1,
          "snapshot carries a real canvas, not the placeholder");
    check(!snapshot.effectName.empty(), "snapshot names the active effect");
    check(snapshot.stats.ticks > 0, "snapshot carries engine stats");

    // The canvas must be a copy rather than a view: the render thread keeps
    // writing its own, and a window painting from shared memory is a race.
    const occam::Texel before = snapshot.canvas.at(0, 0);
    for (int i = 0; i < 4; ++i)
        engine.tick();
    const occam::Texel after = snapshot.canvas.at(0, 0);
    check(before.r == after.r && before.g == after.g && before.b == after.b,
          "a taken snapshot is not mutated by later frames");
}

/// Pinned favourites: the rules, independent of the menu and the state file.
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

/// The per-user state file. Profile and pins share it, so each must survive the
/// other being saved -- a profile switch once rewrote the file with only the
/// profile in it.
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

/// Circuit's lanes and collision test. Collision matters most at a frame hitch:
/// head-on packets close at the sum of their speeds and can swap places inside
/// one tick, so testing only end positions would let them pass through.
void testCircuitGeometry()
{
    section("circuit geometry");
    using namespace occam::circuit;
    checkNear(laneCenterY(0, 12.0f), 4.85f, "lane 0 sits on the top key row", 0.01f);
    checkNear(laneCenterY(5, 12.0f), 11.35f, "lane 5 sits on the bottom key row", 0.01f);

    check(headsCollide({10, 6}, {14, 6}, {14, 6}, {10, 6}), "head-on swap collides");
    check(headsCollide({10, 6}, {10.3f, 6}, {10.5f, 6}, {10.4f, 6}), "adjacent heads collide");
    check(!headsCollide({10, 4.85f}, {14, 4.85f}, {14, 6.15f}, {10, 6.15f}),
          "neighbouring lanes pass");
    check(headsCollide({12, 4}, {12, 8}, {14, 6}, {10, 6}),
          "a turning packet crossing a lane collides");
    check(!headsCollide({0, 6}, {1, 6}, {20, 6}, {19, 6}), "far apart does not");
}

/// Circuit over half an hour: limits hold, bad packets and collisions actually
/// happen, and a frame hitch cannot break it.
void testCircuitEffect()
{
    section("circuit effect");
    occam::Canvas canvas(32, 12);
    occam::CircuitEffect fx{1234u};
    const float dt = 1.0f / 30.0f;
    int maxLive = 0;
    int maxBad = 0;
    for (int i = 0; i < 30 * 60 * 30; ++i)
    {
        canvas.clear();
        fx.render(canvas, static_cast<float>(i) * dt, dt);
        maxLive = std::max(maxLive, fx.livePackets());
        maxBad = std::max(maxBad, fx.liveBadPackets());
    }
    check(maxLive <= 8, "never more than 8 packets");
    check(maxBad <= 2, "never more than 2 bad packets");
    check(maxBad >= 1, "bad packets do appear");
    check(fx.collisions() > 0, "collisions happen over half an hour");
    check(allFinite(canvas), "canvas stays finite");

    canvas.clear();
    fx.render(canvas, 0.0f, 0.25f);
    canvas.clear();
    fx.render(canvas, 0.0f, 5.0f);
    check(allFinite(canvas), "large dt stays finite");
}

/// Snowfall: the bank settles rather than filling the keyboard, keypresses
/// knock snow loose, and the sleigh always finishes its crossing.
void testSnowfall()
{
    section("snowfall");
    occam::Canvas canvas(32, 12);
    occam::SnowfallEffect fx{42u};
    const float dt = 1.0f / 30.0f;
    for (int i = 0; i < 30 * 60 * 30; ++i)
    {
        canvas.clear();
        fx.render(canvas, static_cast<float>(i) * dt, dt);
    }
    check(fx.maxBankDepth() > 0.0f, "snow accumulates");
    check(fx.maxBankDepth() <= 1.35f, "bank is capped at about a key row");
    check(allFinite(canvas), "canvas stays finite");

    const int before = fx.liveFlakes();
    occam::InputEvent press;
    press.x = 0.5f;
    press.y = 0.8f;
    fx.onInput(press);
    check(fx.liveFlakes() > before || before >= 40, "a keypress knocks snow loose");
    for (int k = 0; k < 100; ++k)
    {
        occam::InputEvent mash;
        mash.x = 0.1f * static_cast<float>(k % 10);
        mash.y = 0.9f;
        fx.onInput(mash);
    }
    canvas.clear();
    fx.render(canvas, 0.0f, dt);
    check(allFinite(canvas), "key mashing stays finite");

    // Typing at ~5 keys/s for 30s on the home row: puffs are capped, so the
    // sky keeps snowing and the keyboard does not wash out to white.
    occam::SnowfallEffect typing{9u};
    int minAmbient = 1000;
    int maxPuffs = 0;
    for (int i = 0; i < 30 * 30; ++i)
    {
        if (i % 6 == 0)
        {
            occam::InputEvent key;
            key.x = 0.2f + 0.02f * static_cast<float>((i / 6) % 30);
            key.y = 0.73f;
            typing.onInput(key);
        }
        canvas.clear();
        typing.render(canvas, static_cast<float>(i) * dt, dt);
        maxPuffs = std::max(maxPuffs, typing.livePuffFlakes());
        if (i > 30 * 10)
            minAmbient = std::min(minAmbient, typing.liveFlakes() - typing.livePuffFlakes());
    }
    check(maxPuffs <= 12, "keypress puffs are capped");
    check(minAmbient >= 5, "ambient snow keeps falling while typing");

    // The first sleigh comes a few seconds after the mode starts, so switching
    // to Snowfall shows it rather than leaving it minutes away.
    occam::SnowfallEffect fresh{3u};
    bool earlySleigh = false;
    for (int i = 0; i < 30 * 5 && !earlySleigh; ++i)
    {
        canvas.clear();
        fresh.render(canvas, static_cast<float>(i) * dt, dt);
        earlySleigh = fresh.sleighActive();
    }
    check(earlySleigh, "first sleigh within 5s of starting");

    fx.startSleigh();
    check(fx.sleighActive(), "sleigh starts");
    for (int i = 0; i < 30 * 10; ++i)
    {
        canvas.clear();
        fx.render(canvas, 0.0f, dt);
    }
    check(!fx.sleighActive(), "sleigh finishes within 10s");
}

/// Christmas lights: bulbs far enough apart to read as bulbs, and a keypress
/// flares the nearest one, which then settles.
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
            const auto a = fx.bulbPosition(i);
            const auto b = fx.bulbPosition(j);
            minGap = std::min(minGap, std::hypot(a.x - b.x, a.y - b.y));
        }
    check(minGap >= 1.3f, "bulbs at least a key apart");

    const auto p = fx.bulbPosition(3);
    occam::InputEvent press;
    press.x = p.x / 32.0f;
    press.y = p.y / 12.0f;
    fx.onInput(press);
    check(fx.bulbFlare(3) > 0.9f, "the nearest bulb flares");
    const float dt = 1.0f / 30.0f;
    for (int i = 0; i < 30; ++i)
    {
        canvas.clear();
        fx.render(canvas, static_cast<float>(i) * dt, dt);
    }
    check(fx.bulbFlare(3) < 0.1f, "and settles within a second");

    for (int i = 0; i < 30 * 60 * 30; ++i)
    {
        canvas.clear();
        fx.render(canvas, static_cast<float>(i) * dt, dt);
    }
    // Phases are wrapped: an unbounded float accumulator loses precision and
    // freezes the twinkle after about a week of running, which is exactly how
    // a seasonal profile gets used.
    check(fx.maxPhase() <= 6.2832f, "animation phases stay wrapped");

    for (int k = 0; k < 100; ++k)
    {
        occam::InputEvent mash;
        mash.x = 0.01f * static_cast<float>(k);
        mash.y = 0.7f;
        fx.onInput(mash);
    }
    canvas.clear();
    fx.render(canvas, 0.0f, dt);
    check(allFinite(canvas), "long run and key mashing stay finite");
}

}  // namespace

int main()
{
    std::printf("occam unit tests\n");

    testJson();
    testConfig();
    testCanvas();
    testKeyInput();
    testSnapshot();
    testPins();
    testAppState();
    testCircuitGeometry();
    testCircuitEffect();
    testSnowfall();
    testChristmasLights();

    std::printf("\n%d checks, %d failure(s)\n", gChecks, gFailures);
    return gFailures == 0 ? 0 : 1;
}
