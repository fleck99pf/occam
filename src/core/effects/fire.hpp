#pragma once

#include <vector>

#include "core/effects/effect.hpp"

namespace occam {

/// Classic bottom-up fire, with the soundbar catching the glow above it.
class FireEffect final : public IEffect
{
public:
    FireEffect();

    const char* name() const override { return "fire"; }
    void render(Canvas& canvas, float t, float dt) override;
    Rgb accent() const override { return Rgb{255, 120, 25}; }

    Reaction reaction() const override
    {
        Reaction r;
        r.enabled = true;
        r.color = Rgb{255, 220, 160};
        r.radius = 0.14f;
        r.duration = 0.4f;
        r.softness = 1.6f;
        r.blend = BlendMode::Add;
        return r;
    }

private:
    static constexpr int kWidth = 32;
    static constexpr int kHeight = 12;

    /// One burning spot along the base: a soft hump of fuel that wanders.
    ///
    /// The fuel used to be an independent random walk per column, which is
    /// spatially uncorrelated by construction -- so however the threshold cut
    /// it, the gaps landed at random and the base read as one ragged wall
    /// rather than as separate fires. Discrete sources give it structure, and
    /// the wall still happens on its own whenever several drift together and
    /// burn hard at once.
    struct Flame
    {
        float x = 0.0f;

        /// The slot this fire belongs to. It wanders around this rather than
        /// freely: an unbounded walk lets all five migrate into one another
        /// over a minute or so and pile up at one end, leaving the rest of the
        /// board dark -- which is how five sources end up looking like one.
        float home = 0.0f;

        float drift = 0.0f;     ///< Columns per second, re-aimed occasionally.
        float width = 2.2f;     ///< Falloff sigma, in columns.
        float strength = 0.7f;
        float phase = 0.0f;     ///< Breathes, so flames gutter and revive.
        float rate = 0.5f;
    };

    /// Five sources, though rarely five visible fires: each can gutter down to
    /// nothing and come back, so the count reads as roughly three to five and
    /// keeps changing without ever being redealt.
    static constexpr int kFlames = 5;

    Flame flames_[kFlames]{};

    std::vector<float> heat_;

    /// Per-column fuel, lagging the flame field rather than tracking it
    /// exactly. The lag is what stops a drifting flame from looking like it is
    /// sliding a rigid shape along the base.
    std::vector<float> fuel_;

    float accumulator_ = 0.0f;
    float envelopePhase_ = 0.0f;
    unsigned seed_ = 0xBEEF01u;
};

}  // namespace occam
