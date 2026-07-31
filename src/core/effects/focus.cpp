#include "core/effects/focus.hpp"

#include <cmath>

#include "core/effects/util.hpp"

namespace occam {

void FocusEffect::render(Canvas& canvas, float t, float dt)
{
    (void)dt;

    // A full sine cycle over `period_`, scaled to a few percent either side of
    // the base. Flat across the canvas: no gradient, nothing to track.
    const float phase = std::sin(t / period_ * 6.28318531f);
    const float value = baseValue_ + phase * depth_ * baseValue_;

    const Rgb color = fromHsv(hue_, 0.55f, value);
    canvas.clear(Texel{
        static_cast<float>(color.r) / 255.0f,
        static_cast<float>(color.g) / 255.0f,
        static_cast<float>(color.b) / 255.0f,
        1.0f});
}

}  // namespace occam
