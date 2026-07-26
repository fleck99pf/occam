#pragma once

#include <memory>
#include <string>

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
    /// One mechanism covers every profile's reactivity: Focus wants a tiny
    /// radius and a fast fade so only the struck key lights, Vaporwave wants a
    /// wide slow ripple. Same code, different numbers -- which is the point of
    /// effects being code and profiles being parameters.
    struct Reaction
    {
        bool enabled = false;
        Rgb color{255, 255, 255};
        float radius = 0.04f;      ///< Final radius, in canvas units.
        float duration = 0.25f;    ///< Seconds from strike to fully faded.
        float expand = 0.0f;       ///< 0 = fixed size, 1 = grows to `radius`.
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
    Rgb accent() const override { return Rgb{70, 70, 76}; }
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
    Rgb accent() const override { return Rgb{90, 130, 200}; }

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
        r.radius = 0.075f;
        r.duration = 0.35f;
        r.expand = 0.0f;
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
    Rgb accent() const override { return Rgb{60, 190, 220}; }

    Reaction reaction() const override
    {
        Reaction r;
        r.enabled = true;
        r.color = Rgb{255, 255, 255};
        r.radius = 0.22f;
        r.duration = 0.6f;
        r.expand = 1.0f;
        r.blend = BlendMode::Screen;
        return r;
    }

private:
    float speed_ = 0.15f;
    float scale_ = 2.2f;
};

}  // namespace occam
