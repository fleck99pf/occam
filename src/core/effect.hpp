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
};

/// Every LED black. Not a hand-back to the device's own effect, which would
/// leave it spectrum-cycling; the point is to hold it dark.
class OffEffect final : public IEffect
{
public:
    const char* name() const override { return "off"; }
    void render(Canvas& canvas, float t, float dt) override;
    bool isAnimated() const override { return false; }
};

/// Demoscene sine field. Smooth, resolution-independent and cheap, which is
/// what makes it read well across three devices at different densities.
class PlasmaEffect final : public IEffect
{
public:
    const char* name() const override { return "plasma"; }
    void render(Canvas& canvas, float t, float dt) override;

private:
    float speed_ = 0.15f;
    float scale_ = 2.2f;
};

}  // namespace occam
