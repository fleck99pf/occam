#include "core/effects/off.hpp"

#include "core/effects/util.hpp"

namespace occam {

void OffEffect::render(Canvas& canvas, float t, float dt)
{
    (void)t;
    (void)dt;
    canvas.clear(Texel{0.0f, 0.0f, 0.0f, 1.0f});
}

}  // namespace occam
