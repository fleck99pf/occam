#include "core/effects/util.hpp"

#include <algorithm>
#include <cmath>

namespace occam::fx {

float hashNoise(int x, int y, int seed)
{
    // Integer hash scaled to 0..1.
    unsigned h = static_cast<unsigned>(x) * 374761393u
               + static_cast<unsigned>(y) * 668265263u
               + static_cast<unsigned>(seed) * 2246822519u;
    h = (h ^ (h >> 13)) * 1274126177u;
    h ^= h >> 16;
    return static_cast<float>(h & 0xFFFFFF) / static_cast<float>(0xFFFFFF);
}

float fract(float v)
{
    return v - std::floor(v);
}

void addLight(Canvas& canvas, int x, int y, Rgb color, float intensity)
{
    if (intensity <= 0.0f || x < 0 || y < 0
        || x >= static_cast<int>(canvas.width())
        || y >= static_cast<int>(canvas.height()))
        return;

    Texel& dst = canvas.at(static_cast<std::size_t>(x), static_cast<std::size_t>(y));
    dst.r = std::min(1.0f, dst.r + color.r / 255.0f * intensity);
    dst.g = std::min(1.0f, dst.g + color.g / 255.0f * intensity);
    dst.b = std::min(1.0f, dst.b + color.b / 255.0f * intensity);
    dst.a = 1.0f;
}

void addSoftPoint(Canvas& canvas, float cx, float cy, Rgb color, float intensity,
                  float radius)
{
    for (int y = static_cast<int>(std::floor(cy - radius));
         y <= static_cast<int>(std::ceil(cy + radius)); ++y)
    {
        for (int x = static_cast<int>(std::floor(cx - radius));
             x <= static_cast<int>(std::ceil(cx + radius)); ++x)
        {
            const float dx = (static_cast<float>(x) + 0.5f) - cx;
            const float dy = (static_cast<float>(y) + 0.5f) - cy;
            const float d = std::sqrt(dx * dx + dy * dy);
            addLight(canvas, x, y, color,
                     std::clamp(radius - d, 0.0f, 1.0f) * intensity);
        }
    }
}

float spanCoverage(int cell, float lo, float hi)
{
    const float left = std::max(lo, static_cast<float>(cell));
    const float right = std::min(hi, static_cast<float>(cell) + 1.0f);
    return std::max(0.0f, right - left);
}

void drawRect(Canvas& canvas, float x0, float y0, float x1, float y1,
              Rgb color, float intensity)
{
    for (int y = static_cast<int>(std::floor(y0));
         y <= static_cast<int>(std::ceil(y1)); ++y)
    {
        const float cy = spanCoverage(y, y0, y1);
        if (cy <= 0.0f)
            continue;
        for (int x = static_cast<int>(std::floor(x0));
             x <= static_cast<int>(std::ceil(x1)); ++x)
            addLight(canvas, x, y, color, cy * spanCoverage(x, x0, x1) * intensity);
    }
}

}  // namespace occam::fx
