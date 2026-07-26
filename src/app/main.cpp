#include <chrono>
#include <cstdio>
#include <memory>
#include <string>

#include "core/engine.hpp"
#include "core/leviathan_device.hpp"
#include "core/openrgb_client.hpp"
#include "core/openrgb_device.hpp"
#include "occam/version.hpp"

// Phase 2 work in progress. The tray app and the full profile set replace this;
// for now it wires the engine to real hardware so pacing and the idle path can
// be measured.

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
        std::printf("  %-26s %3zu LEDs  OpenRGB  %zux%zu\n",
                    device->name().c_str(), device->ledCount(),
                    device->width(), device->height());
        engine.addDevice(std::move(device));
    }
}

void runFor(occam::Engine& engine, const char* label, float seconds)
{
    const auto before = engine.stats();
    const auto start = std::chrono::steady_clock::now();

    while (std::chrono::duration<float>(std::chrono::steady_clock::now() - start)
               .count() < seconds)
        engine.tick();

    const auto after = engine.stats();
    const float elapsed =
        std::chrono::duration<float>(std::chrono::steady_clock::now() - start).count();

    const auto ticks = after.ticks - before.ticks;
    const auto renders = after.renders - before.renders;
    const auto writes = after.writes - before.writes;
    const auto skipped = after.skippedWrites - before.skippedWrites;
    const auto idle = after.idleTicks - before.idleTicks;

    std::printf("  %-8s %5llu ticks (%.1f/s)  %5llu renders  %5llu writes  "
                "%5llu skipped  %5llu idle\n",
                label, ticks, static_cast<double>(ticks) / elapsed, renders,
                writes, skipped, idle);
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

    std::printf("\ntick rate %d Hz, high-resolution timer: %s\n\n",
                config.tickHz, engine.timer().isHighResolution() ? "yes" : "NO");

    engine.setEffect(std::make_unique<occam::PlasmaEffect>());
    runFor(engine, "plasma", 8.0f);

    engine.setEffect(std::make_unique<occam::OffEffect>());
    runFor(engine, "off", 8.0f);

    engine.setEffect(std::make_unique<occam::PlasmaEffect>());
    runFor(engine, "plasma", 5.0f);

    engine.shutdown();
    std::printf("\ndone\n");
    return 0;
}
