#pragma once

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
        /// Selects the shape, and is *not* a blend between the two: any value
        /// above zero is a travelling wavefront, and only exactly zero is a
        /// glow. `radius`, `thickness` and `softness` are the dials within
        /// each shape.
        float expand = 0.0f;
        float thickness = 0.12f;   ///< Ripple only: width of the wavefront.

        /// Falloff shape for a glow. 1 is linear, higher is softer-edged with a
        /// brighter core -- which is what makes a flash look lit rather than
        /// stamped on.
        float softness = 2.0f;

        BlendMode blend = BlendMode::Add;
    };

    virtual Reaction reaction() const { return Reaction{}; }
};

}  // namespace occam
