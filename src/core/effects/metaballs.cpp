#include "core/effects/metaballs.hpp"

#include <algorithm>
#include <cmath>

#include "core/effects/util.hpp"

namespace occam {

void MetaballsEffect::render(Canvas& canvas, float t, float dt)
{
    (void)dt;

    // Three blobs on slow Lissajous paths: they drift and merge without ever
    // repeating exactly, which is what keeps it watchable but ignorable.
    struct Ball { float x; float y; float r; };
    const Ball balls[3] = {
        {0.5f + 0.34f * std::sin(t * 0.13f),
         0.5f + 0.30f * std::cos(t * 0.17f), 0.145f},
        {0.5f + 0.30f * std::sin(t * 0.09f + 2.1f),
         0.5f + 0.26f * std::cos(t * 0.21f + 1.3f), 0.120f},
        {0.5f + 0.26f * std::sin(t * 0.23f + 4.2f),
         0.5f + 0.22f * std::cos(t * 0.11f + 3.7f), 0.098f},
    };

    const float aspect = static_cast<float>(canvas.width())
                       / static_cast<float>(canvas.height());

    for (std::size_t py = 0; py < canvas.height(); ++py)
    {
        const float fy = (static_cast<float>(py) + 0.5f)
                       / static_cast<float>(canvas.height());
        for (std::size_t px = 0; px < canvas.width(); ++px)
        {
            const float fx = (static_cast<float>(px) + 0.5f)
                           / static_cast<float>(canvas.width());

            // Standard metaball field: blobs bulge toward each other and merge
            // smoothly as they approach, which is the whole appeal.
            float field = 0.0f;
            for (const Ball& ball : balls)
            {
                const float dx = fx - ball.x;
                const float dy = (fy - ball.y) / aspect;
                field += ball.r * ball.r / (dx * dx + dy * dy + 0.0008f);
            }

            // Threshold around the classic iso-surface at field == 1 instead of
            // scaling the raw field. Scaling spread brightness across the whole
            // canvas, so the blobs had no edge and read as a wash rather than
            // as objects. A narrow band either side of the surface gives them a
            // definite boundary while still merging smoothly when they meet.
            constexpr float kSurfaceIn = 0.80f;
            constexpr float kSurfaceOut = 1.75f;
            const float v = std::clamp((field - kSurfaceIn) / (kSurfaceOut - kSurfaceIn),
                                       0.0f, 1.0f);
            const float shaped = v * v * (3.0f - 2.0f * v);  // smoothstep

            // A faint halo outside the surface keeps them from looking cut out
            // of black, without lighting the whole field.
            const float halo = std::clamp(field * 0.16f, 0.0f, 0.14f);
            const float value = std::min(1.0f, halo + shaped * 0.92f);

            // Violet halo warming to magenta at the core. The previous band
            // put a *blue* core at hue 0.56, squarely inside plasma's range --
            // which is why the two profiles were hard to tell apart whenever
            // plasma drifted cool. Running the other way keeps this one firmly
            // at the magenta end and leaves a clear gap between them.
            canvas.at(px, py) =
                fx::fromRgb(fromHsv(0.72f + shaped * 0.14f, 0.80f, value));
        }
    }
}

}  // namespace occam
