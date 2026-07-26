#pragma once

#include <algorithm>
#include <cstdint>

namespace occam {

struct Rgb
{
    std::uint8_t r = 0;
    std::uint8_t g = 0;
    std::uint8_t b = 0;

    constexpr Rgb() = default;
    constexpr Rgb(std::uint8_t red, std::uint8_t green, std::uint8_t blue)
        : r(red), g(green), b(blue) {}

    friend constexpr bool operator==(Rgb lhs, Rgb rhs)
    {
        return lhs.r == rhs.r && lhs.g == rhs.g && lhs.b == rhs.b;
    }
};

/// Scale a colour by `factor` in [0, 1]. Used for breathing and reactive decay.
constexpr Rgb scale(Rgb c, float factor)
{
    const float f = factor < 0.0f ? 0.0f : (factor > 1.0f ? 1.0f : factor);
    return Rgb{
        static_cast<std::uint8_t>(static_cast<float>(c.r) * f),
        static_cast<std::uint8_t>(static_cast<float>(c.g) * f),
        static_cast<std::uint8_t>(static_cast<float>(c.b) * f)};
}

/// HSV to RGB with h in [0, 1) wrapping, s and v in [0, 1].
///
/// The ambient effects work in hue space because a shared hue is what makes
/// three devices with completely different LED layouts read as one animation.
Rgb fromHsv(float h, float s, float v);

}  // namespace occam
