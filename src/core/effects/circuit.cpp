#include "core/effects/circuit.hpp"

#include <algorithm>
#include <cmath>

#include "core/effects/util.hpp"

namespace occam {

void CircuitEffect::render(Canvas& canvas, float t, float dt)
{
    (void)t;

    const int w = static_cast<int>(canvas.width());
    const int h = static_cast<int>(canvas.height());

    // Static base, identical every frame. Keeping it still is what makes this
    // profile calm: all the motion belongs to the pulses.
    for (int y = 0; y < h; ++y)
    {
        for (int x = 0; x < w; ++x)
        {
            const float n = fx::hashNoise(x, y, 7);
            const float level = n > 0.82f ? 0.26f : (n > 0.72f ? 0.13f : 0.045f);
            canvas.at(static_cast<std::size_t>(x), static_cast<std::size_t>(y)) =
                Texel{level * 0.10f, level, level * 0.92f, 1.0f};
        }
    }

    spawnTimer_ -= dt;
    if (spawnTimer_ <= 0.0f)
    {
        spawnTimer_ = 0.5f + 1.9f * fx::randomUnit(seed_);
        for (Pulse& pulse : pulses_)
        {
            if (pulse.active)
                continue;
            pulse.track = static_cast<int>(fx::nextRandom(seed_) % static_cast<unsigned>(h));
            pulse.position = 0.0f;
            pulse.speed = 0.25f + 0.4f * fx::randomUnit(seed_);
            pulse.active = true;
            break;
        }
    }

    for (Pulse& pulse : pulses_)
    {
        if (!pulse.active)
            continue;
        pulse.position += pulse.speed * dt;
        if (pulse.position > 1.2f)
        {
            pulse.active = false;
            continue;
        }

        const float head = pulse.position * static_cast<float>(w);
        for (int x = 0; x < w; ++x)
        {
            // A short tail behind the head reads as direction of travel.
            const float behind = head - static_cast<float>(x);
            if (behind < 0.0f || behind > 5.0f)
                continue;
            const float intensity = 1.0f - behind / 5.0f;
            Texel& dst = canvas.at(static_cast<std::size_t>(x),
                                   static_cast<std::size_t>(pulse.track));
            dst.r = std::min(1.0f, dst.r + 0.30f * intensity);
            dst.g = std::min(1.0f, dst.g + 1.00f * intensity);
            dst.b = std::min(1.0f, dst.b + 0.90f * intensity);
        }
    }
}

}  // namespace occam
