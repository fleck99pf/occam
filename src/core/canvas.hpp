#pragma once

#include <cstddef>
#include <vector>

#include "core/color.hpp"

namespace occam {

/// How a layer combines with what is already on the canvas.
enum class BlendMode
{
    Overwrite,  ///< Replace outright. What a takeover or a hard cut wants.
    Alpha,      ///< Standard source-over using the layer's alpha.
    Add,        ///< Saturating add. Good for sparks and reactive highlights.
    Screen,     ///< Lightens without clipping as harshly as Add.
    Max,        ///< Per-channel maximum. Keeps highlights without washing out.
};

/// A single pixel with coverage, used while compositing.
struct Texel
{
    float r = 0.0f;
    float g = 0.0f;
    float b = 0.0f;
    float a = 0.0f;
};

/// A low-resolution RGB field covering the whole desk.
///
/// Effects render here rather than into device buffers, and each device samples
/// it at its own LED coordinates. That shared field is what makes three devices
/// with unrelated layouts read as one animation (CLAUDE.md, Phase 2 design).
///
/// Coordinates are normalised: x and y both run 0..1, origin top-left, so an
/// effect never needs to know a device's resolution.
class Canvas
{
public:
    Canvas(std::size_t width, std::size_t height);

    std::size_t width() const { return width_; }
    std::size_t height() const { return height_; }

    void clear(Texel value = {});

    Texel& at(std::size_t x, std::size_t y) { return pixels_[y * width_ + x]; }
    const Texel& at(std::size_t x, std::size_t y) const { return pixels_[y * width_ + x]; }

    /// Bilinear sample at normalised coordinates, clamped at the edges.
    ///
    /// Bilinear rather than nearest because the devices are at different and
    /// very low resolutions; nearest sampling makes a smooth gradient look
    /// stepped on the soundbar's 15 columns.
    Texel sample(float x, float y) const;

    /// Average the canvas over a normalised rectangle.
    ///
    /// This is how diffuse devices read the field. A soundbar throwing indirect
    /// light off a black surface does not show the pixel behind it, it shows the
    /// average of a broad area -- so averaging is not a loss of fidelity here,
    /// it is the correct model of the optics.
    Texel average(float x0, float y0, float x1, float y1) const;

    /// Composite `source` onto this canvas. Both must be the same size.
    void composite(const Canvas& source, BlendMode mode, float opacity = 1.0f);

private:
    std::size_t width_ = 0;
    std::size_t height_ = 0;
    std::vector<Texel> pixels_;
};

/// Blend one texel onto another. Exposed so reactive effects can composite
/// single points without allocating a whole layer.
Texel blend(Texel dst, Texel src, BlendMode mode, float opacity);

/// Convert to an 8-bit colour, applying `brightness` and clamping.
Rgb toRgb(const Texel& texel, float brightness = 1.0f);

}  // namespace occam
