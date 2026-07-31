#include "core/effects/plasma.hpp"

#include <cmath>

#include "core/effects/util.hpp"

namespace occam {

void PlasmaEffect::render(Canvas& canvas, float t, float dt)
{
    (void)dt;

    const float phase = t * speed_;
    const float width = static_cast<float>(canvas.width());
    const float height = static_cast<float>(canvas.height());

    for (std::size_t y = 0; y < canvas.height(); ++y)
    {
        const float fy = static_cast<float>(y) / height;
        for (std::size_t x = 0; x < canvas.width(); ++x)
        {
            const float fx = static_cast<float>(x) / width;

            // Three interfering sine waves, the classic construction. The sum
            // is smooth everywhere, so it survives being sampled at wildly
            // different densities by the keyboard and the soundbar.
            const float a = std::sin((fx * scale_ + phase) * 3.14159265f);
            const float b = std::sin((fy * scale_ * 0.7f + phase * 1.3f) * 3.14159265f);
            const float c = std::sin(((fx + fy) * scale_ * 0.5f + phase * 0.7f)
                                     * 3.14159265f);

            const float value = (a + b + c) / 3.0f;          // -1 .. 1

            // Green through cyan to blue-cyan. Deliberately stops short of
            // violet: the old band ran to 0.77 and collided with metaballs,
            // which owns the violet-to-magenta end. Keeping green in range at
            // all times is also what stops this reading as "the purple one"
            // whenever the field happens to sit high.
            const float hue = 0.42f + value * 0.15f;          // 0.27 .. 0.57
            const float brightness = 0.45f + (value * 0.5f + 0.5f) * 0.55f;

            const Rgb color = fromHsv(hue, 0.8f, brightness);
            canvas.at(x, y) = Texel{
                static_cast<float>(color.r) / 255.0f,
                static_cast<float>(color.g) / 255.0f,
                static_cast<float>(color.b) / 255.0f,
                1.0f};
        }
    }
}

}  // namespace occam
