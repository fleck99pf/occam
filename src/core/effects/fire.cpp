#include "core/effects/fire.hpp"

#include <algorithm>
#include <cmath>

#include "core/effects/util.hpp"

namespace occam {

FireEffect::FireEffect()
    : heat_(static_cast<std::size_t>(kWidth) * kHeight, 0.0f),
      fuel_(static_cast<std::size_t>(kWidth), 0.0f)
{
    // Spread the sources out to begin with, then jitter. Starting them at
    // random positions clusters them, and a cluster is one wide fire rather
    // than several.
    for (int i = 0; i < kFlames; ++i)
    {
        Flame& flame = flames_[i];
        const float slot = (static_cast<float>(i) + 0.5f)
                         / static_cast<float>(kFlames);
        flame.home = slot * kWidth;
        flame.x = flame.home + (fx::randomUnit(seed_) - 0.5f) * 3.0f;
        flame.drift = (fx::randomUnit(seed_) - 0.5f) * 1.2f;
        // Set by the spacing, not by taste. Sources sit 6.4 columns apart, and
        // two gaussians that far apart still sum to over half their strength
        // at the midpoint once sigma reaches 2 -- comfortably above the
        // threshold, so the gap never goes dark and neighbours read as one
        // wide fire. Below about 1.5 the midpoint falls away and they separate.
        flame.width = 1.0f + fx::randomUnit(seed_) * 0.5f;
        flame.phase = fx::randomUnit(seed_) * 6.2831853f;

        // Periods of roughly 7 to 18 seconds, deliberately unrelated to each
        // other so the fires never pulse in unison.
        flame.rate = 0.35f + fx::randomUnit(seed_) * 0.55f;
        flame.strength = 0.6f;
    }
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
            0.62f + 0.38f * std::pow(0.5f + 0.5f * std::sin(envelopePhase_), 1.1f);

        // Move the sources. Drift is re-aimed only occasionally, so a flame
        // wanders with some momentum rather than jittering in place.
        for (Flame& flame : flames_)
        {
            if (fx::randomUnit(seed_) < 0.006f)
                flame.drift = (fx::randomUnit(seed_) - 0.5f) * 1.6f;

            flame.x += flame.drift * stepTime;

            // Turn back at the edge of its territory. Roughly three columns of
            // travel either way is plainly visible without letting a fire walk
            // into its neighbour's slot.
            constexpr float kRoam = 3.2f;
            float offset = flame.x - flame.home;
            if (offset > kRoam || offset < -kRoam)
            {
                offset = std::clamp(offset, -kRoam, kRoam);
                flame.x = flame.home + offset;
                flame.drift = -flame.drift;
            }

            // Dips below zero for part of the cycle, which is what lets a fire
            // gutter out entirely and later revive rather than merely dimming.
            flame.phase += stepTime * flame.rate;
            flame.strength = 0.68f + 0.58f * std::sin(flame.phase);
        }

        for (int x = 0; x < kWidth; ++x)
        {
            // Fuel is the sum of the flames reaching this column. Summing
            // rather than taking a maximum is what produces the wall: when two
            // sources drift together while both burning hard, the overlap adds
            // and the base between them lights up too.
            float target = 0.0f;
            for (const Flame& flame : flames_)
            {
                if (flame.strength <= 0.0f)
                    continue;

                // Shortest distance around the loop, since heat propagation
                // wraps at the edges and the fuel field has to agree with it.
                float d = std::fabs(static_cast<float>(x) - flame.x);
                d = std::min(d, kWidth - d);

                target += flame.strength
                        * std::exp(-(d * d) / (2.0f * flame.width * flame.width));
            }

            fuel_[static_cast<std::size_t>(x)] +=
                (target - fuel_[static_cast<std::size_t>(x)]) * 0.18f;

            // Sub-threshold columns produce no flame at all, so the gaps
            // between sources are genuinely dark rather than merely dimmer.
            // A lower threshold than the old wall used. Narrow sources light
            // far fewer columns, so the same cut left the board dark almost
            // all the time -- fewer fires have to burn taller to still read as
            // a fire rather than as embers.
            const float f = fuel_[static_cast<std::size_t>(x)] * envelope;
            const float seedHeat =
                f < 0.13f ? 0.0f : std::min(1.0f, (f - 0.13f) / 0.87f);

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
