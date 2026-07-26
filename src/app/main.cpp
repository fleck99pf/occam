#include <chrono>
#include <cstdio>
#include <thread>
#include <vector>

#include "core/canvas.hpp"
#include "core/leviathan_device.hpp"
#include "occam/version.hpp"

// Phase 2 work in progress. This drives the soundbar from the shared canvas to
// prove the C++ path end to end; the tray app, OpenRGB backend and the real
// profile set replace it.
int main()
{
    std::printf("%s %s\n", occam::kProjectName, occam::kVersion);

    occam::LeviathanDevice soundbar;
    if (!soundbar.connect())
    {
        std::printf("Leviathan not found. It leaves the USB bus when idle -- "
                    "wake it and retry.\n");
        return 1;
    }
    std::printf("connected: %s (%zu LEDs, %zux%zu)\n", soundbar.name().c_str(),
                soundbar.ledCount(), soundbar.width(), soundbar.height());

    occam::Canvas canvas(32, 12);
    std::vector<occam::Rgb> frame(soundbar.ledCount());

    constexpr int kTickHz = 60;
    constexpr auto kTickDuration = std::chrono::microseconds(1'000'000 / kTickHz);
    const auto start = std::chrono::steady_clock::now();

    std::printf("animating for 10s, then handing the device back...\n");

    while (true)
    {
        const auto now = std::chrono::steady_clock::now();
        const float elapsed =
            std::chrono::duration<float>(now - start).count();
        if (elapsed > 10.0f)
            break;

        // Placeholder plasma, purely to exercise the canvas and sampling path.
        for (std::size_t y = 0; y < canvas.height(); ++y)
        {
            for (std::size_t x = 0; x < canvas.width(); ++x)
            {
                const float fx = static_cast<float>(x) / static_cast<float>(canvas.width());
                const float fy = static_cast<float>(y) / static_cast<float>(canvas.height());
                const float hue = fx * 0.5f + fy * 0.2f + elapsed * 0.15f;
                const occam::Rgb c = occam::fromHsv(hue, 0.85f, 1.0f);
                canvas.at(x, y) = occam::Texel{
                    static_cast<float>(c.r) / 255.0f,
                    static_cast<float>(c.g) / 255.0f,
                    static_cast<float>(c.b) / 255.0f,
                    1.0f};
            }
        }

        // HorizontalWash: each column averages a broad slab, because the bar is
        // a diffuse reflector rather than a row of pixels.
        const occam::CanvasRegion region = soundbar.region();
        for (std::size_t row = 0; row < soundbar.height(); ++row)
        {
            for (std::size_t column = 0; column < soundbar.width(); ++column)
            {
                const float x0 =
                    static_cast<float>(column) / static_cast<float>(soundbar.width());
                const float x1 =
                    static_cast<float>(column + 1) / static_cast<float>(soundbar.width());
                const occam::Texel t =
                    canvas.average(x0, region.y0, x1, region.y0 + region.washHeight);
                frame[row * soundbar.width() + column] = occam::toRgb(t);
            }
        }

        if (!soundbar.present(frame))
        {
            std::printf("write failed; device went away\n");
            return 1;
        }

        std::this_thread::sleep_for(kTickDuration);
    }

    soundbar.releaseToHardware();
    std::printf("done -- handed back to spectrum cycle\n");
    return 0;
}
