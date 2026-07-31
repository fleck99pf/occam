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

    std::vector<float> heat_;

    /// Per-column fuel, drifting rather than redrawn each step. Reseeding from
    /// scratch every frame makes the base pure high-frequency noise, which is
    /// what reads as flicker.
    std::vector<float> fuel_;

    float accumulator_ = 0.0f;
    float envelopePhase_ = 0.0f;
    unsigned seed_ = 0xBEEF01u;
};

}  // namespace occam
