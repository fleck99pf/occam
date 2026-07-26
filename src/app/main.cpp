#include <chrono>
#include <cstdio>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "core/canvas.hpp"
#include "core/leviathan_device.hpp"
#include "core/openrgb_client.hpp"
#include "core/openrgb_device.hpp"
#include "occam/version.hpp"

// Phase 2 work in progress: drives all three devices from one shared canvas to
// check that they read as a single animation. The tray app, the real profile
// set and the proper tick loop replace this.

namespace {

/// Sample the canvas the way a given device reads it.
void sampleDevice(const occam::Canvas& canvas, const occam::IRgbDevice& device,
                  std::vector<occam::Rgb>& out)
{
    const occam::CanvasRegion region = device.region();
    out.resize(device.ledCount());

    switch (device.sampling())
    {
    case occam::Sampling::Point:
        for (std::size_t i = 0; i < out.size(); ++i)
        {
            float x = 0.0f;
            float y = 0.0f;
            device.ledPosition(i, x, y);
            out[i] = occam::toRgb(canvas.sample(x, y));
        }
        break;

    case occam::Sampling::HorizontalWash:
    {
        // Per column, average a broad slab: the soundbar is a diffuse reflector,
        // not a row of pixels, so averaging models the optics rather than
        // throwing away detail it could have shown.
        const std::size_t columns = device.width() > 0 ? device.width() : out.size();
        const std::size_t rows = device.height() > 0 ? device.height() : 1;
        for (std::size_t row = 0; row < rows; ++row)
        {
            for (std::size_t col = 0; col < columns; ++col)
            {
                const float x0 = static_cast<float>(col) / static_cast<float>(columns);
                const float x1 = static_cast<float>(col + 1) / static_cast<float>(columns);
                const occam::Texel t = canvas.average(
                    x0, region.y0, x1, region.y0 + region.washHeight);
                const std::size_t index = row * columns + col;
                if (index < out.size())
                    out[index] = occam::toRgb(t);
            }
        }
        break;
    }

    case occam::Sampling::Ambient:
    {
        // One broad average as an overall tint. The mouse's LEDs are physically
        // scattered, so position would be a fiction.
        const occam::Texel t =
            canvas.average(region.x0, region.y0, region.x1, region.y1);
        const occam::Rgb color = occam::toRgb(t);
        for (auto& led : out)
            led = color;
        break;
    }
    }
}

/// Unmistakable diagnostic: flat saturated colours, three seconds each.
///
/// A hue sweep is a poor test for the soundbar, because a rainbow averaged
/// across a diffuse bar looks exactly like the device's own spectrum cycle. A
/// held solid colour cannot be confused with it.
void renderSolidSteps(occam::Canvas& canvas, float t, const char*& label)
{
    struct Step { occam::Rgb color; const char* name; };
    static const Step steps[] = {
        {{255, 0, 0}, "RED"},
        {{0, 255, 0}, "GREEN"},
        {{0, 0, 255}, "BLUE"},
        {{255, 255, 255}, "WHITE"},
    };

    const int index = static_cast<int>(t / 3.0f) % 4;
    const occam::Rgb c = steps[index].color;
    label = steps[index].name;

    const occam::Texel texel{
        static_cast<float>(c.r) / 255.0f,
        static_cast<float>(c.g) / 255.0f,
        static_cast<float>(c.b) / 255.0f,
        1.0f};
    for (std::size_t y = 0; y < canvas.height(); ++y)
        for (std::size_t x = 0; x < canvas.width(); ++x)
            canvas.at(x, y) = texel;
}

/// Placeholder plasma, to exercise the pipeline before the real effects land.
void renderPlasma(occam::Canvas& canvas, float t)
{
    for (std::size_t y = 0; y < canvas.height(); ++y)
    {
        for (std::size_t x = 0; x < canvas.width(); ++x)
        {
            const float fx = static_cast<float>(x) / static_cast<float>(canvas.width());
            const float fy = static_cast<float>(y) / static_cast<float>(canvas.height());
            const float hue = fx * 0.45f + fy * 0.15f + t * 0.12f;
            const occam::Rgb c = occam::fromHsv(hue, 0.9f, 1.0f);
            canvas.at(x, y) = occam::Texel{
                static_cast<float>(c.r) / 255.0f,
                static_cast<float>(c.g) / 255.0f,
                static_cast<float>(c.b) / 255.0f,
                1.0f};
        }
    }
}

}  // namespace

int main(int argc, char** argv)
{
    std::printf("%s %s\n\n", occam::kProjectName, occam::kVersion);

    // `occam solid` steps through flat colours instead of the plasma, so the
    // soundbar can be told apart from its own spectrum-cycle effect.
    const bool solidMode = argc > 1 && std::string(argv[1]) == "solid";

    std::vector<std::unique_ptr<occam::IRgbDevice>> devices;

    // The soundbar: ours alone, direct HID.
    auto soundbar = std::make_unique<occam::LeviathanDevice>();
    if (soundbar->connect())
    {
        std::printf("  %-26s %3zu LEDs  direct HID\n", soundbar->name().c_str(),
                    soundbar->ledCount());
        devices.push_back(std::move(soundbar));
    }
    else
    {
        std::printf("  Leviathan not found (it leaves the USB bus when idle)\n");
    }

    // Keyboard and mouse: through OpenRGB, the only route Windows permits.
    occam::openrgb::Client client;
    std::vector<occam::openrgb::Controller> controllers;
    if (!client.connect("127.0.0.1", occam::openrgb::kDefaultPort))
    {
        std::printf("  OpenRGB: %s\n", client.lastError().c_str());
    }
    else if (!client.listControllers(controllers))
    {
        std::printf("  OpenRGB: %s\n", client.lastError().c_str());
    }
    else
    {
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
                continue;  // Not ours to drive.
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
            devices.push_back(std::move(device));
        }
    }

    if (devices.empty())
    {
        std::printf("\nNo devices available.\n");
        return 1;
    }

    occam::Canvas canvas(32, 12);
    std::vector<std::vector<occam::Rgb>> frames(devices.size());
    std::vector<int> failures(devices.size(), 0);
    std::vector<int> presented(devices.size(), 0);

    constexpr float kSeconds = 20.0f;
    std::printf("\nanimating all %zu device(s) from one canvas for %.0fs...\n",
                devices.size(), kSeconds);

    const auto start = std::chrono::steady_clock::now();
    int ticks = 0;
    const char* lastLabel = nullptr;
    while (true)
    {
        const float elapsed = std::chrono::duration<float>(
            std::chrono::steady_clock::now() - start).count();
        if (elapsed > kSeconds)
            break;

        if (solidMode)
        {
            const char* label = "";
            renderSolidSteps(canvas, elapsed, label);
            if (label != lastLabel)
            {
                std::printf("  [%4.1fs] all devices -> %s\n", elapsed, label);
                lastLabel = label;
            }
        }
        else
        {
            renderPlasma(canvas, elapsed);
        }

        for (std::size_t i = 0; i < devices.size(); ++i)
        {
            sampleDevice(canvas, *devices[i], frames[i]);
            if (!devices[i]->present(frames[i]))
                ++failures[i];
            else
                ++presented[i];
        }
        ++ticks;

        std::this_thread::sleep_for(std::chrono::milliseconds(16));
    }

    std::printf("%d ticks in %.0fs (%.1f fps)\n", ticks, kSeconds,
                static_cast<float>(ticks) / kSeconds);
    for (std::size_t i = 0; i < devices.size(); ++i)
        std::printf("  %-26s presented %d, failed %d, available=%s\n",
                    devices[i]->name().c_str(), presented[i], failures[i],
                    devices[i]->available() ? "yes" : "no");

    std::printf("holding the last frame for 10s -- watch the devices now\n");
    std::this_thread::sleep_for(std::chrono::seconds(10));

    std::printf("handing back to hardware effects\n");
    for (auto& device : devices)
        device->releaseToHardware();
    return 0;
}
