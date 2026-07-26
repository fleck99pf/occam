#include <windows.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <string>
#include <vector>

#include "core/canvas.hpp"
#include "core/engine.hpp"
#include "core/leviathan_device.hpp"
#include "core/openrgb_client.hpp"
#include "core/openrgb_device.hpp"
#include "occam/version.hpp"
#include "app_state.hpp"
#include "profiles.hpp"
#include "tray.hpp"

namespace {

void attachDevices(occam::Engine& engine, occam::openrgb::Client& client,
                   const occam::Config& config)
{
    // Always register the soundbar, whether or not it answers right now. It
    // powers down and leaves the USB bus when idle, so "absent at startup" is
    // an ordinary state rather than an error -- and a slot that exists will
    // reconnect on its own, whereas a device never added never comes back.
    auto soundbar = std::make_unique<occam::LeviathanDevice>();
    const bool soundbarPresent = soundbar->connect();
    std::printf("  %-26s %3zu LEDs  direct HID  %s\n", soundbar->name().c_str(),
                soundbar->ledCount(),
                soundbarPresent ? "connected" : "absent, will reconnect");
    engine.addDevice(std::move(soundbar));

    // refresh() fills the client's own cache, which is what devices later
    // re-resolve against. Listing into a local vector left that cache empty, so
    // the very first connect() reported every device missing.
    if (!client.connect(config.openRgbHost, config.openRgbPort)
        || !client.refresh())
    {
        std::printf("  OpenRGB: %s\n", client.lastError().c_str());
        return;
    }
    std::printf("  OpenRGB protocol %u, %zu controller(s)\n",
                client.protocolVersion(), client.controllers().size());

    for (const auto& controller : client.controllers())
    {
        std::string id;
        occam::Sampling sampling = occam::Sampling::Point;
        occam::CanvasRegion region;

        if (controller.name.find("Ornata") != std::string::npos)
        {
            id = "ornata_v2";
            sampling = occam::Sampling::Point;
            region = occam::CanvasRegion{0.0f, 0.35f, 1.0f, 1.0f, 0.0f};
        }
        else if (controller.name.find("Basilisk") != std::string::npos)
        {
            id = "basilisk_v3";
            sampling = occam::Sampling::Ambient;
            region = occam::CanvasRegion{0.55f, 0.55f, 1.0f, 1.0f, 0.0f};
        }
        else
        {
            continue;
        }

        auto device = std::make_unique<occam::OpenRgbDevice>(
            client, controller, id, sampling, region);
        if (!device->hasDirectMode())
        {
            std::printf("  %-26s has no Direct mode; skipping\n",
                        device->name().c_str());
            continue;
        }
        device->connect();
        std::printf("  %-26s %3zu LEDs  OpenRGB\n", device->name().c_str(),
                    device->ledCount());
        engine.addDevice(std::move(device));
    }
}

/// Decide where output goes, and hide the console window if it is ours.
///
/// A tray app must not show a console, but the obvious fix -- building for the
/// Windows subsystem -- breaks redirection: with no console, output has to go to
/// CONOUT$ or a file, and CONOUT$ bypasses pipes, so `occam selftest | ...`
/// captures nothing at all.
///
/// So the console subsystem is kept and the two cases are distinguished by
/// *ownership*. GetConsoleProcessList reports how many processes share this
/// console: exactly one means Windows made it for us, so it is ours to hide and
/// nobody is reading it. More than one means we inherited a terminal, which must
/// be left alone -- hiding it would hide the window someone is typing in.
std::string setupOutput()
{
    DWORD owners[2] = {};
    const DWORD count = GetConsoleProcessList(owners, 2);
    const bool consoleIsOurs = count == 1;

    if (!consoleIsOurs)
    {
        // Inherited a terminal: leave stdout exactly as it is so redirection and
        // pipes behave normally.
        std::setvbuf(stdout, nullptr, _IONBF, 0);
        return {};
    }

    // Our own console, which means nothing is watching it: hide the window and
    // send output to a log instead. Without this every diagnostic is lost, and
    // the hotplug bugs proved how much that costs.
    if (HWND console = GetConsoleWindow())
        ShowWindow(console, SW_HIDE);

    // %LOCALAPPDATA% rather than %PROGRAMDATA%: per-user and reliably writable
    // even when running unelevated.
    const char* localAppData = std::getenv("LOCALAPPDATA");
    if (localAppData == nullptr)
        return {};

    const std::string directory = std::string(localAppData) + "\\occam";
    CreateDirectoryA(directory.c_str(), nullptr);
    const std::string logPath = directory + "\\occam.log";

    FILE* stream = nullptr;
    if (freopen_s(&stream, logPath.c_str(), "w", stdout) != 0)
        return {};
    freopen_s(&stream, logPath.c_str(), "a", stderr);
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    return logPath;
}

}  // namespace

/// Drive an effect for `seconds`, then report what each device actually holds.
///
/// Exists because "Off left devices partly lit" was invisible from the engine's
/// own success counts -- every write reported fine. Checking the last frame
/// actually presented is what catches a device stranded on a stale one.
int selfTest(occam::Engine& engine)
{
    const auto run = [&engine](const char* profileId, float seconds) {
        engine.setEffect(occam::profiles()[occam::profileIndex(profileId)].create());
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
        occam::Rgb brightest{};
        for (const occam::Rgb& c : slot.lastPresented)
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
int keyTest(occam::Engine& engine)
{
    engine.setEffect(occam::profiles()[occam::profileIndex("focus")].create());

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

        std::vector<std::vector<occam::Rgb>> before;
        for (std::size_t i = 0; i < engine.deviceCount(); ++i)
            before.push_back(engine.slot(i).lastPresented);

        if (withKeys)
            for (int vk : {'A', 'S', 'D', 'F', 'J', 'K'})
                engine.postKey(vk);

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
        if (wantsReactive && slot.device->layout() == occam::Layout::Matrix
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
    occam::Canvas canvas(32, 12);
    const float dt = 1.0f / 30.0f;

    std::printf("  %-14s %8s %8s %8s %8s\n",
                "profile", "mean", "peak", "cover%", "dark%");

    for (const auto& profile : occam::profiles())
    {
        auto effect = profile.create();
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
                    const occam::Texel& c = canvas.at(x, y);
                    const float v = (c.r + c.g + c.b) / 3.0f;
                    total += v;
                    if (v > 0.30f)
                        ++covered;
                    peak = std::max(peak, v);
                }
            }
            const float cells =
                static_cast<float>(canvas.width() * canvas.height());
            const float mean = total / cells;
            meanSum += mean;
            coverSum += static_cast<float>(covered) / cells;
            if (mean < 0.08f)
                ++darkFrames;
            ++frames;
        }

        std::printf("  %-14s %8.3f %8.3f %7.1f%% %7.1f%%\n", profile.id,
                    meanSum / frames, peak, 100.0f * coverSum / frames,
                    100.0f * darkFrames / frames);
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
int hotplugTest(occam::Engine& engine)
{
    engine.setEffect(occam::profiles()[occam::profileIndex("plasma")].create());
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
    auto effect = occam::profiles()[occam::profileIndex(profileId)].create();
    occam::Canvas canvas(32, 12);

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
            const occam::Texel& c = canvas.at(x, y);
            const float v = std::min(1.0f, (c.r + c.g + c.b) / 3.0f * 2.0f);
            std::printf("%c", ramp[static_cast<int>(v * 9.0f)]);
        }
        std::printf("|\n");
    }
    return 0;
}

int main(int argc, char** argv)
{
    // Unbuffered throughout: this process blocks in a message loop for hours, so
    // anything still sitting in a buffer is effectively lost. _IOLBF would not
    // help -- the Windows CRT implements line buffering as full buffering.
    const std::string logPath = setupOutput();

    std::printf("%s %s\n\n", occam::kProjectName, occam::kVersion);
    if (!logPath.empty())
        std::printf("log: %s\n", logPath.c_str());

    // Scan for a subcommand anywhere, and reject anything unrecognised.
    //
    // Previously the mode had to be argv[1] and anything else fell through to
    // launching the tray, so a typo or a misplaced flag started a background app
    // instead of reporting a mistake -- which looks exactly like a hang.
    std::string command;
    std::vector<std::string> positional;
    for (int i = 1; i < argc; ++i)
    {
        const std::string arg = argv[i];
        if (arg.rfind("--", 0) == 0)
        {
            ++i;  // every flag we take has a value
            continue;
        }
        if (command.empty())
            command = arg;
        else
            positional.push_back(arg);
    }

    const auto number = [&positional](std::size_t index, float fallback) {
        return index < positional.size()
            ? std::strtof(positional[index].c_str(), nullptr) : fallback;
    };

    if (command == "preview")
    {
        if (positional.empty())
        {
            std::printf("usage: occam preview <profile> [seconds]\n");
            return 2;
        }
        return previewEffect(positional[0].c_str(), number(1, 6.0f));
    }
    if (command == "effectstat")
        return effectStat(number(0, 60.0f));

    const bool knownCommand = command.empty() || command == "selftest"
                           || command == "keytest" || command == "hotplugtest";
    if (!knownCommand)
    {
        std::printf("unknown command '%s'\n", command.c_str());
        std::printf("usage: occam [selftest|keytest|hotplugtest|effectstat|preview]\n");
        std::printf("            [--profile <id>] [--config <path>]\n");
        return 2;
    }

    // A restart hands us the outgoing process id. Wait for it to exit before
    // opening anything, so the two never contend for the same device handles.
    for (int i = 1; i + 1 < argc; ++i)
    {
        if (std::string(argv[i]) != "--restart-after")
            continue;
        const DWORD pid = static_cast<DWORD>(std::strtoul(argv[i + 1], nullptr, 10));
        HANDLE previous = OpenProcess(SYNCHRONIZE, FALSE, pid);
        if (previous != nullptr)
        {
            WaitForSingleObject(previous, 10000);
            CloseHandle(previous);
        }
        break;
    }

    // Load the config file. Missing is fine -- a fresh install has none -- but a
    // malformed one is reported rather than silently ignored, since silently
    // running on defaults is exactly how a typo goes unnoticed for weeks.
    std::string configPath = occam::defaultConfigPath();
    for (int i = 1; i + 1 < argc; ++i)
        if (std::string(argv[i]) == "--config")
            configPath = argv[i + 1];

    occam::Config config;
    std::string configError;
    bool usedDefaults = false;
    if (!occam::loadConfig(configPath, config, configError, &usedDefaults))
    {
        std::printf("config error: %s\n", configError.c_str());
        std::printf("continuing on defaults\n");
        config = occam::Config::defaults();
    }
    else
    {
        std::printf("config: %s\n",
                    usedDefaults ? "using built-in defaults (no file)"
                                 : configPath.c_str());
    }

    occam::Engine engine(config);
    occam::openrgb::Client client;
    attachDevices(engine, client, config);

    if (engine.deviceCount() == 0)
    {
        std::printf("\nNo devices available.\n");
        return 1;
    }

    if (command == "selftest")
    {
        const int result = selfTest(engine);
        engine.shutdown();
        return result;
    }

    if (command == "hotplugtest")
    {
        const int result = hotplugTest(engine);
        engine.shutdown();
        return result;
    }

    if (command == "keytest")
    {
        const int result = keyTest(engine);
        engine.shutdown();
        return result;
    }

    // An explicit --profile wins; otherwise restore whatever was last chosen;
    // otherwise fall back to a sensible default.
    std::string startProfile;
    for (int i = 1; i + 1 < argc; ++i)
        if (std::string(argv[i]) == "--profile")
            startProfile = argv[i + 1];

    if (startProfile.empty())
        startProfile = occam::AppState::load().profileId;
    if (startProfile.empty())
        startProfile = "focus";

    std::printf("\nstarting on profile: %s\n",
                occam::profiles()[occam::profileIndex(startProfile.c_str())].label);

    occam::TrayApp app;
    if (!app.initialise(engine, startProfile))
    {
        std::printf("\nAnother instance is already running.\n");
        return 1;
    }

    std::printf("\nrunning in the tray -- right-click the icon to switch profile\n");
    const int code = app.run();

    engine.shutdown();
    std::printf("exited\n");
    return code;
}
