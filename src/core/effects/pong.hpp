#pragma once

#include "core/effects/effect.hpp"

namespace occam {

/// The classic game, played slowly by two indifferent opponents.
///
/// Deliberately unhurried: a rally lasts several seconds, so it reads as
/// something happening in the corner of your eye rather than a game demanding
/// to be watched. Everything is drawn with subpixel coverage, because at 32x12
/// a hard-edged ball jumping a whole cell at a time looks broken rather than
/// retro -- antialiasing is what buys smooth motion at this resolution.
class PongEffect final : public IEffect
{
public:
    /// Which way the ball travels between the paddles.
    ///
    /// Vertical is not merely rotated: the canvas is 32x12, so the two axes are
    /// nothing alike. Travelling vertically crosses from the soundbar down to
    /// the keyboard's near row, which makes the two devices one playfield --
    /// but with only 12 cells of run, so speed and paddle size are derived from
    /// the field rather than hardcoded.
    enum class Orientation
    {
        Horizontal,
        Vertical,
    };

    explicit PongEffect(Orientation orientation = Orientation::Horizontal);

    const char* name() const override
    {
        return orientation_ == Orientation::Vertical ? "pong_vertical" : "pong";
    }

    void render(Canvas& canvas, float t, float dt) override;
    int preferredTickHz() const override { return 40; }

    Rgb accent() const override
    {
        // Both Pongs are near-white, but the vertical one leans cool so the two
        // are still separable in the menu.
        return orientation_ == Orientation::Vertical ? Rgb{190, 225, 245}
                                                     : Rgb{235, 240, 230};
    }

    Reaction reaction() const override
    {
        Reaction r;
        r.enabled = true;
        r.color = Rgb{200, 230, 255};
        r.radius = 0.09f;
        r.duration = 0.3f;
        r.softness = 2.0f;
        r.blend = BlendMode::Add;
        return r;
    }

private:
    void serve(bool towardHigh);
    void step(float dt, float along, float across);

    Orientation orientation_ = Orientation::Horizontal;

    // Position and velocity in "along" (paddle-to-paddle) and "across" axes, so
    // one simulation serves both orientations. Mapping to x/y happens only when
    // drawing.
    float ballAlong_ = 0.5f;
    float ballAcross_ = 0.5f;
    float velAlong_ = 0.0f;
    float velAcross_ = 0.0f;

    float lowPaddle_ = 0.5f;
    float highPaddle_ = 0.5f;

    /// Aim error per rally, so the opponents miss occasionally instead of
    /// rallying forever. A game that never scores has no events in it.
    float lowError_ = 0.0f;
    float highError_ = 0.0f;

    float flashLow_ = 0.0f;
    float flashHigh_ = 0.0f;

    /// Recent ball positions, in canvas cells, newest last.
    ///
    /// A single lit cell moving across a 32x12 field is genuinely hard to
    /// follow, especially in vertical play where the two long paddles light far
    /// more cells than the ball does. A short fading tail makes it trackable
    /// without making it brighter than everything else.
    static constexpr int kTrailLength = 7;
    float trailX_[kTrailLength]{};
    float trailY_[kTrailLength]{};
    int trailCount_ = 0;
    unsigned seed_ = 0x504F4E47u;
};

}  // namespace occam
