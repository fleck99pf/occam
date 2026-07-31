#include "diagnostics.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include "core/canvas.hpp"
#include "core/layout.hpp"
#include "profiles.hpp"

namespace occam::diagnostics {

/// Drive an effect for `seconds`, then report what each device actually holds.
///
/// Exists because "Off left devices partly lit" was invisible from the engine's
/// own success counts -- every write reported fine. Checking the last frame
/// actually presented is what catches a device stranded on a stale one.
int selfTest(Engine& engine)
{
    const auto run = [&engine](const char* profileId, float seconds) {
        engine.setEffect(profiles()[profileIndex(profileId)].create());
        const auto start = std::chrono::steady_clock::now();
        while (std::chrono::duration<float>(
                   std::chrono::steady_clock::now() - start).count() < seconds)
            engine.tick();
    };

    run("plasma", 2.0f);
    std::printf("  plasma settled\n");

    run("off", 2.0f);

    bool clean = true;
    for (std::size_t i = 0; i < engine.deviceCount(); ++i)
    {
        const auto& slot = engine.slot(i);
        int lit = 0;
        Rgb brightest{};
        for (const Rgb& c : slot.lastPresented)
        {
            if (c.r != 0 || c.g != 0 || c.b != 0)
            {
                ++lit;
                if (c.r + c.g + c.b > brightest.r + brightest.g + brightest.b)
                    brightest = c;
            }
        }
        std::printf("  %-26s %3d/%zu LEDs lit after Off%s\n",
                    slot.device->name().c_str(), lit, slot.lastPresented.size(),
                    lit == 0 ? "" : "   <-- STILL LIT");
        if (lit != 0)
        {
            clean = false;
            std::printf("      brightest residual: %02x %02x %02x\n",
                        brightest.r, brightest.g, brightest.b);
        }
    }

    std::printf("\n%s\n", clean ? "PASS: every device fully dark on Off"
                                : "FAIL: a device kept colour after Off");
    return clean ? 0 : 1;
}

/// Check that keypresses map to LEDs, and that reactivity honours per-device
/// participation -- a keypress must not touch the mouse.
int keyTest(Engine& engine)
{
    engine.setEffect(profiles()[profileIndex("focus")].create());

    int mapped = 0;
    for (std::size_t i = 0; i < engine.deviceCount(); ++i)
    {
        const auto& slot = engine.slot(i);
        int found = 0;
        for (int vk = 0; vk < 256; ++vk)
        {
            float x = 0.0f;
            float y = 0.0f;
            if (slot.device->keyPosition(vk, x, y))
                ++found;
        }
        if (found > 0)
            std::printf("  %-26s maps %d virtual keys to LEDs\n",
                        slot.device->name().c_str(), found);
        mapped += found;
    }
    if (mapped == 0)
    {
        std::printf("\nFAIL: no device mapped any key\n");
        return 1;
    }

    // Measure how much each device moves over a sample window with no input.
    // Focus breathes, so its ambient colour drifts on its own -- without this
    // control, that drift is indistinguishable from a reaction, and the mouse
    // gets accused of leaking when it is only breathing.
    const auto measure = [&engine](bool withKeys) {
        for (int i = 0; i < 20; ++i)
            engine.tick();

        std::vector<std::vector<Rgb>> before;
        for (std::size_t i = 0; i < engine.deviceCount(); ++i)
            before.push_back(engine.slot(i).lastPresented);

        if (withKeys)
            for (int vk : {'A', 'S', 'D', 'F', 'J', 'K'})
            {
                // Release each key straight after pressing it. The engine now
                // discards a make code for a key it already believes is held,
                // so leaving these down would silently suppress every later
                // round of this measurement.
                engine.postKey(vk, true);
                engine.postKey(vk, false);
            }

        std::vector<int> peak(engine.deviceCount(), 0);
        for (int step = 0; step < 8; ++step)
        {
            engine.tick();
            for (std::size_t i = 0; i < engine.deviceCount(); ++i)
            {
                const auto& frame = engine.slot(i).lastPresented;
                if (frame.size() != before[i].size())
                    continue;
                for (std::size_t l = 0; l < frame.size(); ++l)
                {
                    const int d = std::abs(int(frame[l].r) - int(before[i][l].r))
                                + std::abs(int(frame[l].g) - int(before[i][l].g))
                                + std::abs(int(frame[l].b) - int(before[i][l].b));
                    peak[i] = std::max(peak[i], d);
                }
            }
        }
        return peak;
    };

    const std::vector<int> drift = measure(false);
    const std::vector<int> reacted = measure(true);

    bool pass = true;
    for (std::size_t i = 0; i < engine.deviceCount(); ++i)
    {
        const auto& slot = engine.slot(i);
        const bool wantsReactive = slot.config.participation.reactive;
        const int attributable = reacted[i] - drift[i];

        std::printf("  %-26s reactive=%-3s drift %3d, with keys %3d -> from input %d\n",
                    slot.device->name().c_str(), wantsReactive ? "yes" : "no",
                    drift[i], reacted[i], attributable);

        // A margin over measured drift, so ordinary breathing never trips this.
        constexpr int kMargin = 6;

        if (!wantsReactive && attributable > kMargin)
        {
            std::printf("      <-- FAIL: reacted despite reactive=false\n");
            pass = false;
        }
        if (wantsReactive && slot.device->layout() == Layout::Matrix
            && attributable <= kMargin)
        {
            std::printf("      <-- FAIL: keyboard did not react to a keypress\n");
            pass = false;
        }
    }

    std::printf("\n%s\n", pass ? "PASS: reactivity respected participation"
                               : "FAIL: reactivity did not respect participation");
    return pass ? 0 : 1;
}

/// Render effects headlessly and report how bright and how covered they are.
///
/// "Too intense" and "does not read as objects" are measurable rather than
/// purely subjective: mean brightness says how much of the keyboard is lit at
/// once, and coverage -- the share of cells above a threshold -- distinguishes
/// distinct shapes from an even wash.
int effectStat(float seconds)
{
    Canvas canvas(32, 12);
    const float dt = 1.0f / 30.0f;

    std::printf("  %-14s %8s %8s %8s %8s %8s %6s\n",
                "profile", "mean", "peak", "cover%", "dark%", "motion", "sat");

    for (const auto& profile : profiles())
    {
        auto effect = profile.create();
        // Motion: mean absolute change per cell between consecutive frames.
        // "Interesting, not distracting" is the whole design constraint for
        // these profiles, and until now nothing measured the distracting half.
        Canvas previous(32, 12);
        bool havePrevious = false;
        float motionSum = 0.0f;
        float satSum = 0.0f;
        long satCells = 0;
        float meanSum = 0.0f;
        float peak = 0.0f;
        float coverSum = 0.0f;
        int frames = 0;
        int darkFrames = 0;

        for (float t = 0.0f; t < seconds; t += dt)
        {
            effect->render(canvas, t, dt);
            float total = 0.0f;
            int covered = 0;
            for (std::size_t y = 0; y < canvas.height(); ++y)
            {
                for (std::size_t x = 0; x < canvas.width(); ++x)
                {
                    const Texel& c = canvas.at(x, y);
                    const float v = (c.r + c.g + c.b) / 3.0f;
                    total += v;
                    if (v > 0.30f)
                        ++covered;

                    // Saturation of the lit cells only -- additive effects wash
                    // out to white by clipping every channel, which brightness
                    // alone cannot show.
                    //
                    // Gated on the strongest channel rather than on `covered`.
                    // Coverage averages R,G,B, so a fully saturated red peaks
                    // at 0.33 and can barely pass its threshold while anything
                    // near-white sails through -- gating saturation on that
                    // measures the washed-out cells and calls it the average.
                    const float high = std::max({c.r, c.g, c.b});
                    const float low = std::min({c.r, c.g, c.b});
                    if (high > 0.35f)
                    {
                        satSum += (high - low) / high;
                        ++satCells;
                    }
                    peak = std::max(peak, v);
                }
            }
            if (havePrevious)
            {
                float delta = 0.0f;
                for (std::size_t y = 0; y < canvas.height(); ++y)
                    for (std::size_t x = 0; x < canvas.width(); ++x)
                    {
                        const Texel& a = canvas.at(x, y);
                        const Texel& b = previous.at(x, y);
                        delta += std::fabs(a.r - b.r) + std::fabs(a.g - b.g)
                               + std::fabs(a.b - b.b);
                    }
                motionSum += delta
                    / static_cast<float>(canvas.width() * canvas.height() * 3);
            }
            previous = canvas;
            havePrevious = true;

            const float cells =
                static_cast<float>(canvas.width() * canvas.height());
            const float mean = total / cells;
            meanSum += mean;
            coverSum += static_cast<float>(covered) / cells;
            if (mean < 0.08f)
                ++darkFrames;
            ++frames;
        }

        std::printf("  %-14s %8.3f %8.3f %7.1f%% %7.1f%% %8.4f %6.2f\n", profile.id,
                    meanSum / frames, peak, 100.0f * coverSum / frames,
                    100.0f * darkFrames / frames,
                    frames > 1 ? motionSum / static_cast<float>(frames - 1)
                               : 0.0f,
                    satCells > 0 ? satSum / static_cast<float>(satCells) : 0.0f);
    }
    return 0;
}

/// Force each device to drop, then confirm the engine recovers it without
/// disturbing the others.
///
/// This is the half of hotplug that does not need physical access: a real KVM
/// switch or a soundbar powering down still has to be tested by hand, but the
/// recovery logic -- retry, re-present, and above all *isolation* -- is
/// exercisable here.
int hotplugTest(Engine& engine)
{
    engine.setEffect(profiles()[profileIndex("plasma")].create());
    for (int i = 0; i < 60; ++i)
        engine.tick();

    bool pass = true;

    for (std::size_t victim = 0; victim < engine.deviceCount(); ++victim)
    {
        const std::string name = engine.slot(victim).device->name();

        // Only exercise devices that are actually here. The soundbar powers
        // down and leaves the USB bus when idle, so "absent" is an ordinary
        // state -- failing the suite for it would make the test report the
        // room's state rather than the code's.
        if (!engine.slot(victim).device->available())
        {
            std::printf("  %-26s absent; skipped\n", name.c_str());
            continue;
        }

        // Record what the survivors are doing, so we can tell whether one
        // device dropping stalls the rest.
        std::vector<std::uint64_t> writesBefore;
        for (std::size_t i = 0; i < engine.deviceCount(); ++i)
            writesBefore.push_back(engine.slot(i).writes);

        engine.slot(victim).device->disconnect();
        engine.notifyDeviceChange();

        for (int i = 0; i < 90; ++i)
            engine.tick();

        const bool recovered = engine.slot(victim).device->available();
        std::printf("  %-26s dropped -> %s\n", name.c_str(),
                    recovered ? "reconnected" : "STILL DOWN");
        if (!recovered)
            pass = false;

        for (std::size_t i = 0; i < engine.deviceCount(); ++i)
        {
            if (i == victim)
                continue;
            if (!engine.slot(i).device->available())
                continue;   // already down for its own reasons; not our doing

            const std::uint64_t moved = engine.slot(i).writes - writesBefore[i];
            if (moved == 0)
            {
                std::printf("      <-- FAIL: %s stopped while %s was down\n",
                            engine.slot(i).device->name().c_str(), name.c_str());
                pass = false;
            }
        }
    }

    std::printf("\n%s\n", pass
        ? "PASS: every device recovered, and none stalled while another was down"
        : "FAIL: a device did not recover, or one dropping affected the others");
    return pass ? 0 : 1;
}

/// Print an effect as ASCII, one character per canvas cell.
///
/// Cheap way to check an effect's *layout* without hardware: whether shapes land
/// in the band intended for them, which is the kind of mistake that is obvious
/// on sight and invisible in a brightness average.
int previewEffect(const char* profileId, float atTime)
{
    auto effect = profiles()[profileIndex(profileId)].create();
    Canvas canvas(32, 12);

    // Step from zero so simulations reach the requested moment naturally.
    const float dt = 1.0f / 40.0f;
    for (float t = 0.0f; t < atTime; t += dt)
        effect->render(canvas, t, dt);

    const char* ramp = " .:-=+*#%@";
    std::printf("%s at t=%.1fs   (rows 0-4 = soundbar band, 4-11 = keyboard)\n\n",
                profileId, atTime);
    for (std::size_t y = 0; y < canvas.height(); ++y)
    {
        std::printf("  %2zu |", y);
        for (std::size_t x = 0; x < canvas.width(); ++x)
        {
            const Texel& c = canvas.at(x, y);
            const float v = std::min(1.0f, (c.r + c.g + c.b) / 3.0f * 2.0f);
            std::printf("%c", ramp[static_cast<int>(v * 9.0f)]);
        }
        std::printf("|\n");
    }

    // The canvas is not what reaches the LEDs. The Ornata is a 6x22 matrix
    // point-sampled from a 32x12 canvas, so one key spans roughly 1.45 by 1.3
    // canvas cells: a feature smaller than that can fall between two keys and
    // effectively disappear, or blur across several. Judging an effect from the
    // canvas alone hid exactly that -- a starfield that read clearly here
    // arrived at the keyboard as an even glow with no stars in it.
    constexpr int kKeyRows = 6;
    constexpr int kKeyCols = 22;

    std::printf("\n  as the keyboard samples it (%dx%d keys)\n\n",
                kKeyCols, kKeyRows);
    for (int row = 0; row < kKeyRows; ++row)
    {
        std::printf("     |");
        for (int col = 0; col < kKeyCols; ++col)
        {
            const float gx = (static_cast<float>(col) + 0.5f)
                           / static_cast<float>(kKeyCols);
            const float gy = (static_cast<float>(row) + 0.5f)
                           / static_cast<float>(kKeyRows);
            const Texel c = canvas.sample(
                layout::kKeyboard.x0
                    + gx * (layout::kKeyboard.x1 - layout::kKeyboard.x0),
                layout::kKeyboard.y0
                    + gy * (layout::kKeyboard.y1 - layout::kKeyboard.y0));
            const float v = std::min(1.0f, (c.r + c.g + c.b) / 3.0f * 2.0f);
            std::printf("%c", ramp[static_cast<int>(v * 9.0f)]);
        }
        std::printf("|\n");
    }
    return 0;
}

}  // namespace occam::diagnostics
