#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "core/canvas.hpp"

namespace occam {

/// A keypress or click, already translated to canvas coordinates.
///
/// Deliberately carries position, never key identity: the engine has no use for
/// *which* character was typed, and not carrying it means it cannot leak.
struct InputEvent
{
    float x = 0.0f;
    float y = 0.0f;
    float strength = 1.0f;
    bool fromKeyboard = true;
};

/// One ambient effect, rendering into the shared canvas.
///
/// Effects are code; profiles are data that select an effect and give it a
/// palette and parameters (CLAUDE.md, Phase 2 design).
class IEffect
{
public:
    virtual ~IEffect() = default;

    virtual const char* name() const = 0;

    /// Render the base layer for time `t`, `dt` seconds after the last call.
    virtual void render(Canvas& canvas, float t, float dt) = 0;

    /// Whether this effect changes on its own.
    ///
    /// False lets the engine drop to an idle tick instead of recomputing a
    /// frame that cannot have changed. This is what makes Off and Focus cost
    /// nothing over a working day, and it is a stronger guarantee than relying
    /// on frame comparison alone.
    virtual bool isAnimated() const { return true; }

    /// Reactive input. Effects that ignore input need not override this.
    virtual void onInput(const InputEvent& event) { (void)event; }

    /// Whether a recent input means the effect must redraw even though
    /// isAnimated() is false -- a Focus keypress fading out, for instance.
    virtual bool needsRedraw() const { return false; }

    /// Tick rate this effect actually needs, or 0 to use the configured rate.
    ///
    /// A 30-second breath does not need 60fps. Declaring a lower rate saves the
    /// render cost outright, where frame-comparison only saves the write.
    virtual int preferredTickHz() const { return 0; }

    /// Accent colour for the tray icon, so the icon says which profile is live.
    virtual Rgb accent() const { return Rgb{120, 120, 130}; }

    /// How this effect responds to a keypress.
    ///
    /// One mechanism covers every profile's reactivity -- same code, different
    /// numbers, which is the point of effects being code and profiles being
    /// parameters. Reactions span a spectrum:
    ///
    ///   glow    `expand = 0`  a soft radial falloff centred on the key. Even
    ///                         the most restrained profile wants a little of
    ///                         this -- a single hard-edged pixel reads as a
    ///                         glitch rather than a response.
    ///   ripple  `expand = 1`  a wavefront travelling outward, `thickness`
    ///                         wide. A `radius` beyond ~1.2 reaches the canvas
    ///                         corners, giving a full-desk ripple.
    struct Reaction
    {
        bool enabled = false;
        Rgb color{255, 255, 255};

        /// Glow: radius of the falloff. Ripple: how far the wavefront travels.
        /// Measured in canvas widths, so 1.0 spans the whole desk.
        float radius = 0.08f;

        float duration = 0.3f;     ///< Seconds from strike to fully faded.
        float expand = 0.0f;       ///< 0 = fixed glow, 1 = travelling wavefront.
        float thickness = 0.12f;   ///< Ripple only: width of the wavefront.

        /// Falloff shape for a glow. 1 is linear, higher is softer-edged with a
        /// brighter core -- which is what makes a flash look lit rather than
        /// stamped on.
        float softness = 2.0f;

        BlendMode blend = BlendMode::Add;
    };

    virtual Reaction reaction() const { return Reaction{}; }
};

/// Every LED black. Not a hand-back to the device's own effect, which would
/// leave it spectrum-cycling; the point is to hold it dark.
class OffEffect final : public IEffect
{
public:
    const char* name() const override { return "off"; }
    void render(Canvas& canvas, float t, float dt) override;
    bool isAnimated() const override { return false; }
    Rgb accent() const override { return Rgb{68, 68, 74}; }
};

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

/// Deterministic noise. Effects need repeatable pseudo-randomness for static
/// patterns like circuit traces, and a shared helper keeps that out of each
/// effect's body.
float hashNoise(int x, int y, int seed = 0);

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
    float scroll_ = 0.35f;    ///< Grid lines per second toward the viewer.
};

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
        r.color = Rgb{120, 255, 235};
        r.radius = 0.12f;
        r.duration = 0.45f;
        r.softness = 2.0f;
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

/// Conway's Game of Life, seeded by typing.
///
/// 6x22 is a genuinely good size for Life rather than a compromise, and
/// keypresses seeding live cells means typing feeds the simulation: the
/// interaction and the artwork are the same thing. Settles into still lifes and
/// blinkers when left alone.
class LifeEffect final : public IEffect
{
public:
    LifeEffect();

    const char* name() const override { return "life"; }
    void render(Canvas& canvas, float t, float dt) override;
    void onInput(const InputEvent& event) override;
    int preferredTickHz() const override { return 30; }
    Rgb accent() const override { return Rgb{125, 220, 80}; }

    Reaction reaction() const override
    {
        Reaction r;
        r.enabled = true;
        r.color = Rgb{200, 255, 210};
        r.radius = 0.07f;
        r.duration = 0.25f;
        r.blend = BlendMode::Add;
        return r;
    }

private:
    void step();
    std::size_t index(int x, int y) const;
    int neighbours(int x, int y) const;

    static constexpr int kWidth = 32;
    static constexpr int kHeight = 12;
    static constexpr float kStepInterval = 0.42f;  ///< Slow enough to follow.

    std::vector<std::uint8_t> cells_;
    std::vector<std::uint8_t> next_;
    std::vector<float> age_;      ///< Fades a cell in and out between steps.
    float accumulator_ = 0.0f;
    unsigned seed_ = 0x1234567u;
    int generations_ = 0;
};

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

/// Two or three blobs drifting and merging, lava-lamp fashion.
class MetaballsEffect final : public IEffect
{
public:
    const char* name() const override { return "metaballs"; }
    void render(Canvas& canvas, float t, float dt) override;
    int preferredTickHz() const override { return 40; }
    Rgb accent() const override { return Rgb{165, 75, 245}; }

    Reaction reaction() const override
    {
        Reaction r;
        r.enabled = true;
        r.color = Rgb{240, 210, 255};
        r.radius = 0.16f;
        r.duration = 0.5f;
        r.softness = 2.4f;
        r.blend = BlendMode::Screen;
        return r;
    }
};

}  // namespace occam
