#pragma once

#include "core/effects/effect.hpp"

namespace occam {

/// Geometry for Circuit's packets, separate from the effect so it can be tested.
namespace circuit {

/// One lane per keyboard row. The keyboard is the only device that can show a
/// packet crisply, so lanes follow its rows rather than the canvas's.
inline constexpr int kLaneCount = 6;

/// Lane centre in canvas cells.
float laneCenterY(int lane, float canvasHeight);

struct Vec2
{
    float x = 0.0f;
    float y = 0.0f;
};

/// Whether two heads, each moving linearly from *0 to *1 over one tick, came
/// within `radius` cells of each other at any moment of it.
bool headsCollide(Vec2 a0, Vec2 a1, Vec2 b0, Vec2 b1, float radius = 0.6f);

}  // namespace circuit

/// Dim static traces with occasional pulses running along them.
///
/// The base pattern never moves, which is what keeps it calm; all the motion is
/// a handful of pulses travelling paths that were already there.
class CircuitEffect final : public IEffect
{
public:
    const char* name() const override { return "circuit"; }
    void render(Canvas& canvas, float t, float dt) override;
    int preferredTickHz() const override { return 30; }
    Rgb accent() const override { return Rgb{0, 200, 140}; }

    Reaction reaction() const override
    {
        Reaction r;
        r.enabled = true;
        // Reads as a node on the board briefly energising. The base is almost
        // black, so Add carries it -- the old settings were understated less
        // because of the colour than the geometry: radius 0.12 with a squared
        // falloff lights barely a key and a half.
        r.color = Rgb{160, 255, 245};
        r.radius = 0.24f;
        r.duration = 0.70f;
        r.softness = 1.5f;
        r.blend = BlendMode::Add;
        return r;
    }

private:
    struct Pulse
    {
        int track = 0;        ///< Which row carries it.
        float position = 0.0f;
        float speed = 0.35f;
        bool active = false;
    };

    static constexpr int kPulseCount = 5;
    Pulse pulses_[kPulseCount]{};
    float spawnTimer_ = 0.0f;
    unsigned seed_ = 0x9E3779B9u;
};

}  // namespace occam
