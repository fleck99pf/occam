#include <windows.h>

#include <algorithm>
#include <cstdio>
#include <io.h>
#include <share.h>
#include <cstdlib>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "core/canvas.hpp"
#include "core/engine.hpp"
#include "core/layout.hpp"
#include "core/leviathan_device.hpp"
#include "core/openrgb_client.hpp"
#include "core/openrgb_device.hpp"
#include "occam/version.hpp"
#include "app_state.hpp"
#include "diagnostics.hpp"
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
    std::set<std::string> found;
    const bool serverReachable =
        client.connect(config.openRgbHost, config.openRgbPort) && client.refresh();

    if (!serverReachable)
        std::printf("  OpenRGB: %s\n", client.lastError().c_str());
    else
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
            region = occam::layout::kKeyboard;
        }
        else if (controller.name.find("Basilisk") != std::string::npos)
        {
            id = "basilisk_v3";
            sampling = occam::Sampling::Ambient;
            region = occam::layout::kMouse;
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
        found.insert(id);
        engine.addDevice(std::move(device));
    }

    // Say so loudly when an expected device never turned up.
    //
    // Devices are identified by matching a substring of OpenRGB's device name,
    // so an OpenRGB update that renames one would drop it from our control with
    // no error at all -- "not found" is indistinguishable from "not present".
    // A warning turns that from a silent failure into an obvious one.
    // Reported whether or not the server answered: both "OpenRGB is down" and
    // "OpenRGB is up but your keyboard is not in its list" leave a device
    // undriven, and only one of the two is otherwise mentioned at all.
    for (const char* expected : {"ornata_v2", "basilisk_v3"})
    {
        if (found.count(expected) != 0)
            continue;
        std::printf("  WARNING: '%s' is not being driven", expected);
        if (!serverReachable)
            std::printf(" -- OpenRGB is unreachable.\n");
        else
            std::printf(".\n           Absent from OpenRGB's %zu controller(s). "
                        "If the hardware is present, OpenRGB may have renamed "
                        "it -- check the name match in attachDevices.\n",
                        client.controllers().size());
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
    // GetEnvironmentVariableA rather than getenv: this is a Windows-only binary
    // already calling Win32 here, and the CRT function is deprecated on MSVC.
    //
    // Both bounds matter. The call returns 0 only when the variable is absent;
    // when the buffer is too small it returns the size it *wanted* and leaves
    // the buffer undefined, so testing for 0 alone would accept a garbage path
    // and plant the log directory at the root of the drive.
    char localAppData[MAX_PATH] = {};
    const DWORD length =
        GetEnvironmentVariableA("LOCALAPPDATA", localAppData, MAX_PATH);
    if (length == 0 || length >= MAX_PATH)
        return {};

    const std::string directory = std::string(localAppData) + "\\occam";
    CreateDirectoryA(directory.c_str(), nullptr);
    const std::string logPath = directory + "\\occam.log";

    // _fsopen with _SH_DENYNO, rather than freopen_s, so the log stays readable
    // while we hold it. freopen_s opens it exclusively, which means the log is
    // inaccessible for exactly as long as the process is running -- that is,
    // during every fault it exists to explain. Diagnosing a hotplug failure on
    // 2026-08-03 meant working without it entirely.
    FILE* file = _fsopen(logPath.c_str(), "w", _SH_DENYNO);
    if (file == nullptr)
        return {};

    // Point the standard streams at that shared handle and drop the extra
    // descriptor; both then write through a handle others may read.
    _dup2(_fileno(file), _fileno(stdout));
    _dup2(_fileno(file), _fileno(stderr));
    std::fclose(file);

    std::setvbuf(stdout, nullptr, _IONBF, 0);
    std::setvbuf(stderr, nullptr, _IONBF, 0);
    return logPath;
}

}  // namespace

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
        return occam::diagnostics::previewEffect(positional[0].c_str(), number(1, 6.0f));
    }
    if (command == "effectstat")
        return occam::diagnostics::effectStat(number(0, 60.0f));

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
        const int result = occam::diagnostics::selfTest(engine);
        engine.shutdown();
        return result;
    }

    if (command == "hotplugtest")
    {
        const int result = occam::diagnostics::hotplugTest(engine);
        engine.shutdown();
        return result;
    }

    if (command == "keytest")
    {
        const int result = occam::diagnostics::keyTest(engine);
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
