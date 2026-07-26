#include "core/color.hpp"

#include <cmath>

namespace occam {

Rgb fromHsv(float h, float s, float v)
{
    h -= std::floor(h);  // wrap into [0, 1)
    s = std::clamp(s, 0.0f, 1.0f);
    v = std::clamp(v, 0.0f, 1.0f);

    const float sector = h * 6.0f;
    const int index = static_cast<int>(sector) % 6;
    const float frac = sector - std::floor(sector);

    const float p = v * (1.0f - s);
    const float q = v * (1.0f - s * frac);
    const float t = v * (1.0f - s * (1.0f - frac));

    float r = 0.0f;
    float g = 0.0f;
    float b = 0.0f;
    switch (index)
    {
    case 0: r = v; g = t; b = p; break;
    case 1: r = q; g = v; b = p; break;
    case 2: r = p; g = v; b = t; break;
    case 3: r = p; g = q; b = v; break;
    case 4: r = t; g = p; b = v; break;
    default: r = v; g = p; b = q; break;
    }

    const auto toByte = [](float value) {
        return static_cast<std::uint8_t>(std::lround(value * 255.0f));
    };
    return Rgb{toByte(r), toByte(g), toByte(b)};
}

}  // namespace occam
