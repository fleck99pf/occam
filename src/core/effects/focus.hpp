#pragma once

#include "core/effects/effect.hpp"

namespace occam {

/// Near-static: one dim colour with a very slow, shallow breath.
///
/// Deliberately boring. This is the profile for when the lights should be
/// present but never catch the eye, so the breath is a few percent over half a
/// minute rather than anything you would notice moving.
class FocusEffect final : public IEffect
{
public:
    const char* name() const override { return "focus"; }
    void render(Canvas& canvas, float t, float dt) override;

    /// A 30-second cycle needs nowhere near 60fps.
    int preferredTickHz() const override { return 10; }
    Rgb accent() const override { return Rgb{110, 120, 195}; }

    /// The key you pressed, gone in a third of a second. No ripple and no
    /// travelling wave -- but it does have to be *visible*.
    ///
    /// The first attempt used a 0.035 radius, which on a 32-wide canvas is
    /// about one cell: at the keyboard's sampling density that lit roughly one
    /// key at low contrast, which read as nothing happening. "Understated" has
    /// to stay above the threshold of being noticed at all.
    Reaction reaction() const override
    {
        Reaction r;
        r.enabled = true;
        r.color = Rgb{210, 235, 255};
        r.radius = 0.10f;
        r.duration = 0.35f;
        r.expand = 0.0f;
        r.softness = 2.2f;   // bright core, neighbours catch a little light
        r.blend = BlendMode::Add;
        return r;
    }

private:
    float period_ = 30.0f;
    float depth_ = 0.06f;
    float baseValue_ = 0.32f;
    float hue_ = 0.58f;
};

}  // namespace occam
