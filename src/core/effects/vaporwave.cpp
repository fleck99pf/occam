#include "core/effects/vaporwave.hpp"

#include <algorithm>
#include <cmath>

#include "core/effects/util.hpp"

namespace occam {

void VaporwaveEffect::render(Canvas& canvas, float t, float dt)
{
    (void)dt;

    const float width = static_cast<float>(canvas.width());
    const float height = static_cast<float>(canvas.height());

    // The sun drifts along the horizon rather than sitting still. On the
    // soundbar, which averages away all detail, that drift is the only thing
    // distinguishing this from a static gradient.
    const float sunX = 0.5f + 0.28f * std::sin(t * 0.06f);
    const float sunY = horizon_ * 0.55f;

    for (std::size_t py = 0; py < canvas.height(); ++py)
    {
        const float fy = (static_cast<float>(py) + 0.5f) / height;
        for (std::size_t px = 0; px < canvas.width(); ++px)
        {
            const float fx = (static_cast<float>(px) + 0.5f) / width;

            if (fy < horizon_)
            {
                // Sky: magenta at the horizon deepening to violet above.
                const float up = fy / horizon_;
                Texel sky = fx::mix(fx::fromRgb(Rgb{255, 60, 170}),
                                fx::fromRgb(Rgb{40, 10, 90}), up);

                const float dx = fx - sunX;
                const float dy = (fy - sunY) / (horizon_ * 1.6f) * 0.5f;
                const float d = std::sqrt(dx * dx + dy * dy);
                if (d < 0.20f)
                {
                    // Banded sun, as the genre requires.
                    const float core = 1.0f - d / 0.20f;
                    const bool band = std::fmod(fy * 26.0f, 2.4f) < 1.5f;
                    sky = fx::mix(sky, fx::fromRgb(Rgb{255, 220, 120}),
                              core * (band ? 1.0f : 0.45f));
                }
                canvas.at(px, py) = sky;
                continue;
            }

            // Ground: a grid receding to the horizon. Perspective comes from
            // 1/z spacing, so lines bunch together as they approach it.
            const float below = (fy - horizon_) / (1.0f - horizon_);
            const float z = 1.0f / std::max(0.04f, below);

            // Symmetric about the line centre, matching the verticals below.
            // A bare fract() ramps up to full brightness and then wraps, which
            // snaps the row from its brightest to black in one frame -- every
            // grid line strobing off as it scrolls. Folding the phase makes a
            // line fade in and back out instead.
            const float rowPhase =
                std::fabs(fx::fract(z * 0.30f - t * scroll_) - 0.5f);
            const float rowLine = 1.0f - std::min(1.0f, rowPhase * 9.0f);

            // Verticals converge on a vanishing point straight ahead.
            const float perspectiveX = (fx - 0.5f) * z;
            const float colPhase = std::fabs(fx::fract(perspectiveX * 0.7f + 0.5f) - 0.5f);
            const float colLine = 1.0f - std::min(1.0f, colPhase * 14.0f);

            const float line = std::max(rowLine, colLine);

            // Near the horizon z grows without bound, so a cell spans several
            // grid periods and the lines there are shimmer rather than
            // geometry. Fading them out over the top of the ground removes the
            // aliasing instead of averaging it, and reads as haze.
            const float horizonFade = std::min(1.0f, below * 3.5f);
            const float depthFade = horizonFade * (0.18f + 0.52f * below);

            canvas.at(px, py) = fx::mix(fx::fromRgb(Rgb{20, 5, 45}),
                                    fx::fromRgb(Rgb{70, 205, 195}), line * depthFade);
        }
    }
}

}  // namespace occam
