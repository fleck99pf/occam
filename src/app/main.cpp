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

int main()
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
