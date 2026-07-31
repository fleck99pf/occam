#pragma once

#include "core/effects/effect.hpp"

namespace occam {

/// Sunset over a perspective grid.
///
/// Uses the desk layout directly: the soundbar sits above the keyboard, so the
/// sky band carries the gradient and the drifting sun while the keyboard draws
/// the grid receding to a horizon. This is the profile that most depends on the
/// two devices being treated as one canvas.
class VaporwaveEffect final : public IEffect
{
public:
    const char* name() const override { return "vaporwave"; }
    void render(Canvas& canvas, float t, float dt) override;
    Rgb accent() const override { return Rgb{250, 65, 175}; }

    Reaction reaction() const override
    {
        Reaction r;
        r.enabled = true;
        r.color = Rgb{80, 240, 255};   // cyan over the magenta base
        r.radius = 0.9f;
        r.duration = 0.8f;
        r.expand = 1.0f;
        r.thickness = 0.22f;
        r.blend = BlendMode::Screen;
        return r;
    }

private:
    float horizon_ = 0.34f;   ///< Canvas y where sky meets ground.
    float scroll_ = 0.24f;    ///< Grid lines per second toward the viewer.
};

}  // namespace occam
