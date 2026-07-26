#include "core/canvas.hpp"

#include <algorithm>
#include <cmath>

namespace occam {
namespace {

constexpr float clamp01(float v)
{
    return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v);
}

Texel lerp(const Texel& a, const Texel& b, float t)
{
    return Texel{
        a.r + (b.r - a.r) * t,
        a.g + (b.g - a.g) * t,
        a.b + (b.b - a.b) * t,
        a.a + (b.a - a.a) * t};
}

}  // namespace

Canvas::Canvas(std::size_t width, std::size_t height)
    : width_(width), height_(height), pixels_(width * height)
{
}

void Canvas::clear(Texel value)
{
    std::fill(pixels_.begin(), pixels_.end(), value);
}

Texel Canvas::sample(float x, float y) const
{
    if (pixels_.empty())
        return {};

    // Map normalised coordinates onto pixel centres, so sampling the exact
    // centre of a pixel returns that pixel untouched rather than a blend.
    const float fx = clamp01(x) * static_cast<float>(width_) - 0.5f;
    const float fy = clamp01(y) * static_cast<float>(height_) - 0.5f;

    const float floorX = std::floor(fx);
    const float floorY = std::floor(fy);
    const float tx = fx - floorX;
    const float ty = fy - floorY;

    const auto clampX = [this](long v) {
        return static_cast<std::size_t>(
            std::clamp<long>(v, 0, static_cast<long>(width_) - 1));
    };
    const auto clampY = [this](long v) {
        return static_cast<std::size_t>(
            std::clamp<long>(v, 0, static_cast<long>(height_) - 1));
    };

    const std::size_t x0 = clampX(static_cast<long>(floorX));
    const std::size_t x1 = clampX(static_cast<long>(floorX) + 1);
    const std::size_t y0 = clampY(static_cast<long>(floorY));
    const std::size_t y1 = clampY(static_cast<long>(floorY) + 1);

    const Texel top = lerp(at(x0, y0), at(x1, y0), tx);
    const Texel bottom = lerp(at(x0, y1), at(x1, y1), tx);
    return lerp(top, bottom, ty);
}

Texel blend(Texel dst, Texel src, BlendMode mode, float opacity)
{
    const float alpha = clamp01(src.a * clamp01(opacity));

    switch (mode)
    {
    case BlendMode::Overwrite:
        // Still respects opacity, so a takeover can fade in rather than cut.
        return Texel{
            dst.r + (src.r - dst.r) * clamp01(opacity),
            dst.g + (src.g - dst.g) * clamp01(opacity),
            dst.b + (src.b - dst.b) * clamp01(opacity),
            dst.a + (src.a - dst.a) * clamp01(opacity)};

    case BlendMode::Alpha:
        return Texel{
            dst.r * (1.0f - alpha) + src.r * alpha,
            dst.g * (1.0f - alpha) + src.g * alpha,
            dst.b * (1.0f - alpha) + src.b * alpha,
            std::max(dst.a, alpha)};

    case BlendMode::Add:
        return Texel{
            dst.r + src.r * alpha,
            dst.g + src.g * alpha,
            dst.b + src.b * alpha,
            std::max(dst.a, alpha)};

    case BlendMode::Screen:
        return Texel{
            1.0f - (1.0f - dst.r) * (1.0f - src.r * alpha),
            1.0f - (1.0f - dst.g) * (1.0f - src.g * alpha),
            1.0f - (1.0f - dst.b) * (1.0f - src.b * alpha),
            std::max(dst.a, alpha)};

    case BlendMode::Max:
    default:
        return Texel{
            std::max(dst.r, src.r * alpha),
            std::max(dst.g, src.g * alpha),
            std::max(dst.b, src.b * alpha),
            std::max(dst.a, alpha)};
    }
}

Texel Canvas::average(float x0, float y0, float x1, float y1) const
{
    if (pixels_.empty())
        return {};

    if (x1 < x0) std::swap(x0, x1);
    if (y1 < y0) std::swap(y0, y1);

    // The rectangle is half-open: [x0, x1). The cell that merely *starts* at x1
    // is not part of the range.
    //
    // This was previously inclusive at both ends, which made every range one
    // cell too wide -- a soundbar column averaged a slab overlapping its
    // neighbour's, blurring the wash more than the optics call for. Caught by a
    // unit test, not by looking at it; at this resolution the difference is
    // invisible on the hardware.
    const auto firstIndex = [](float v, std::size_t extent) {
        const float scaled = clamp01(v) * static_cast<float>(extent);
        return static_cast<std::size_t>(std::clamp<long>(
            static_cast<long>(std::floor(scaled)), 0,
            static_cast<long>(extent) - 1));
    };
    const auto lastIndex = [](float v, std::size_t extent) {
        const float scaled = clamp01(v) * static_cast<float>(extent);
        return static_cast<std::size_t>(std::clamp<long>(
            static_cast<long>(std::ceil(scaled)) - 1, 0,
            static_cast<long>(extent) - 1));
    };

    const std::size_t px0 = firstIndex(x0, width_);
    const std::size_t px1 = std::max(px0, lastIndex(x1, width_));
    const std::size_t py0 = firstIndex(y0, height_);
    const std::size_t py1 = std::max(py0, lastIndex(y1, height_));

    Texel sum;
    std::size_t count = 0;
    for (std::size_t y = py0; y <= py1; ++y)
    {
        for (std::size_t x = px0; x <= px1; ++x)
        {
            const Texel& t = at(x, y);
            sum.r += t.r;
            sum.g += t.g;
            sum.b += t.b;
            sum.a += t.a;
            ++count;
        }
    }

    if (count == 0)
        return {};

    const float inv = 1.0f / static_cast<float>(count);
    return Texel{sum.r * inv, sum.g * inv, sum.b * inv, sum.a * inv};
}

void Canvas::composite(const Canvas& source, BlendMode mode, float opacity)
{
    if (source.width_ != width_ || source.height_ != height_)
        return;

    for (std::size_t i = 0; i < pixels_.size(); ++i)
        pixels_[i] = blend(pixels_[i], source.pixels_[i], mode, opacity);
}

Rgb toRgb(const Texel& texel, float brightness)
{
    const float scaleFactor = brightness < 0.0f ? 0.0f : brightness;
    const auto channel = [scaleFactor](float v) {
        return static_cast<std::uint8_t>(std::lround(clamp01(v * scaleFactor) * 255.0f));
    };
    return Rgb{channel(texel.r), channel(texel.g), channel(texel.b)};
}

}  // namespace occam
