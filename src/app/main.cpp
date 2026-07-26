#include <windows.h>

#include <cstdio>
#include <memory>
#include <string>

#include "core/engine.hpp"
#include "core/leviathan_device.hpp"
#include "core/openrgb_client.hpp"
#include "core/openrgb_device.hpp"
#include "occam/version.hpp"
#include "profiles.hpp"
#include "tray.hpp"

namespace {

void attachDevices(occam::Engine& engine, occam::openrgb::Client& client)
{
    auto soundbar = std::make_unique<occam::LeviathanDevice>();
    if (soundbar->connect())
    {
        std::printf("  %-26s %3zu LEDs  direct HID\n", soundbar->name().c_str(),
                    soundbar->ledCount());
        engine.addDevice(std::move(soundbar));
    }
    else
    {
        std::printf("  Leviathan not found (it leaves the USB bus when idle)\n");
    }

    std::vector<occam::openrgb::Controller> controllers;
    if (!client.connect("127.0.0.1", occam::openrgb::kDefaultPort)
        || !client.listControllers(controllers))
    {
        std::printf("  OpenRGB: %s\n", client.lastError().c_str());
        return;
    }
    std::printf("  OpenRGB protocol %u, %zu controller(s)\n",
                client.protocolVersion(), controllers.size());

    for (auto& controller : controllers)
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

int main(int argc, char** argv)
{
    std::printf("%s %s\n\n", occam::kProjectName, occam::kVersion);

    occam::Config config = occam::Config::defaults();
    occam::Engine engine(config);
    occam::openrgb::Client client;
    attachDevices(engine, client);

    if (engine.deviceCount() == 0)
    {
        std::printf("\nNo devices available.\n");
        return 1;
    }

    if (argc > 1 && std::string(argv[1]) == "selftest")
    {
        const int result = selfTest(engine);
        engine.shutdown();
        return result;
    }

    occam::TrayApp app;
    if (!app.initialise(engine, "focus"))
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
