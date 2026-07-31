#pragma once

#include "core/effects/effect.hpp"

namespace occam {

/// Demoscene sine field. Smooth, resolution-independent and cheap, which is
/// what makes it read well across three devices at different densities.
class PlasmaEffect final : public IEffect
{
public:
    const char* name() const override { return "plasma"; }
    void render(Canvas& canvas, float t, float dt) override;
    Rgb accent() const override { return Rgb{40, 170, 240}; }

    Reaction reaction() const override
    {
        Reaction r;
        r.enabled = true;
        r.color = Rgb{255, 255, 255};
        r.radius = 1.3f;     // past the corners: a full-desk ripple
        r.duration = 0.9f;
        r.expand = 1.0f;
        r.thickness = 0.28f;
        r.blend = BlendMode::Screen;
        return r;
    }

private:
    float speed_ = 0.15f;
    float scale_ = 2.2f;
};

}  // namespace occam
