#include "core/effects/fire.hpp"

#include <algorithm>
#include <cmath>

#include "core/effects/util.hpp"

namespace occam {

FireEffect::FireEffect()
    : heat_(static_cast<std::size_t>(kWidth) * kHeight, 0.0f),
      fuel_(static_cast<std::size_t>(kWidth), 0.5f)
{
}

void FireEffect::render(Canvas& canvas, float t, float dt)
{
    (void)t;

    // Fixed-step, so the look does not change with frame rate. Bounded, so a
    // stall cannot turn into a burst of catch-up simulation.
    accumulator_ += dt;
    const float stepTime = 1.0f / 30.0f;
    for (int steps = 0; accumulator_ >= stepTime && steps < 4; ++steps)
    {
        accumulator_ -= stepTime;

        // A slow global envelope, so the fire genuinely dies down at times
        // rather than burning at full height forever. Without this the whole
        // keyboard stays lit permanently, which is too much for a work machine.
        envelopePhase_ += stepTime * 0.13f;   // a lull roughly every ~45s
        const float envelope =
            0.52f + 0.48f * std::pow(0.5f + 0.5f * std::sin(envelopePhase_), 1.1f);

        // Per-column fuel drifts rather than being redrawn each step. Reseeding
        // from scratch every frame is what made this flicker: the source was
        // pure high-frequency noise. Drifting fuel gives flames that wander and
        // gutter, and lets individual columns fall dark for a while.
        for (int x = 0; x < kWidth; ++x)
        {
            // Biased upward: an unbiased walk averages 0.5, which after the
            // envelope and threshold left almost nothing burning at all.
            const float target = 0.52f + 0.48f * fx::randomUnit(seed_);
            fuel_[static_cast<std::size_t>(x)] +=
                (target - fuel_[static_cast<std::size_t>(x)]) * 0.07f;

            // Sub-threshold columns produce no flame at all, so there are gaps
            // along the base instead of a continuous wall of fire.
            const float f = fuel_[static_cast<std::size_t>(x)] * envelope;
            const float seedHeat = f < 0.19f ? 0.0f : (f - 0.19f) / 0.81f;

            heat_[static_cast<std::size_t>(kHeight - 1) * kWidth + x] =
                seedHeat * (0.85f + 0.15f * fx::randomUnit(seed_));
        }

        for (int y = 0; y < kHeight - 1; ++y)
        {
            for (int x = 0; x < kWidth; ++x)
            {
                const int below = y + 1;
                const int left = (x - 1 + kWidth) % kWidth;
                const int right = (x + 1) % kWidth;
                const float sum =
                    heat_[static_cast<std::size_t>(below) * kWidth + left]
                    + heat_[static_cast<std::size_t>(below) * kWidth + x] * 2.0f
                    + heat_[static_cast<std::size_t>(below) * kWidth + right];

                const float cool = 0.050f + 0.040f * fx::randomUnit(seed_);
                heat_[static_cast<std::size_t>(y) * kWidth + x] =
                    std::max(0.0f, sum * 0.25f - cool);
            }
        }
    }

    for (std::size_t y = 0; y < canvas.height(); ++y)
    {
        const int gy = static_cast<int>(y * kHeight / canvas.height());
        for (std::size_t x = 0; x < canvas.width(); ++x)
        {
            const int gx = static_cast<int>(x * kWidth / canvas.width());
            const float heat = std::clamp(
                heat_[static_cast<std::size_t>(gy) * kWidth + gx], 0.0f, 1.0f);

            // Black to red to orange to yellow to white: the classic ramp, and
            // soft enough that it survives the soundbar averaging it.
            Texel c;
            if (heat < 0.35f)
                c = fx::mix(fx::fromRgb(Rgb{0, 0, 0}), fx::fromRgb(Rgb{160, 20, 0}), heat / 0.35f);
            else if (heat < 0.65f)
                c = fx::mix(fx::fromRgb(Rgb{160, 20, 0}), fx::fromRgb(Rgb{255, 120, 10}),
                        (heat - 0.35f) / 0.30f);
            else if (heat < 0.88f)
                c = fx::mix(fx::fromRgb(Rgb{255, 120, 10}), fx::fromRgb(Rgb{255, 210, 60}),
                        (heat - 0.65f) / 0.23f);
            else
                c = fx::mix(fx::fromRgb(Rgb{255, 210, 60}), fx::fromRgb(Rgb{255, 250, 220}),
                        (heat - 0.88f) / 0.12f);
            canvas.at(x, y) = c;
        }
    }
}

}  // namespace occam
