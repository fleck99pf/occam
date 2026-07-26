#pragma once

#include <cstddef>
#include <span>
#include <string>
#include <vector>

#include "core/color.hpp"

namespace occam {

/// Which effect categories a device takes part in.
///
/// Per CLAUDE.md this is configuration, never a hardcoded property of a device:
/// a keypress ripple must not touch the mouse even though the mouse is in the
/// ambient rotation.
struct Participation
{
    bool ambient = true;
    bool reactive = false;
};

/// How a device's LEDs are laid out, so effects can address them sensibly.
enum class Layout
{
    Zones,   ///< A handful of independent zones, no meaningful geometry.
    Strip,   ///< LEDs in a line; position along it is meaningful.
    Matrix,  ///< Addressable grid; supports per-key effects like ripple.
};

/// How a device reads the shared canvas.
///
/// This is about a device's optical character, not its LED count. The soundbar
/// has 15 columns but throws indirect light off a black surface, so it reads as
/// a background glow: horizontal position lands, detail does not. Sampling it
/// as a wide average is not a compromise, it is what a diffuse reflector
/// physically does.
enum class Sampling
{
    /// Bilinear sample at each LED's own coordinate. Crisp; the keyboard.
    Point,

    /// Per column, average a broad vertical slab of the canvas. Preserves
    /// horizontal motion, discards vertical detail and sharpness.
    HorizontalWash,

    /// One broad average of the whole field, used as an overall tint. For
    /// devices whose LEDs have no meaningful position, like the mouse.
    Ambient,
};

/// Where a device sits on the shared canvas, in normalised 0..1 coordinates.
struct CanvasRegion
{
    float x0 = 0.0f;
    float y0 = 0.0f;
    float x1 = 1.0f;
    float y1 = 1.0f;

    /// How far beyond its own region a HorizontalWash device averages. The
    /// soundbar's glow is not confined to the strip of canvas directly behind
    /// it, so widening the sample keeps it consistent with the keyboard below.
    float washHeight = 0.5f;
};

/// One device the engine can push frames to.
///
/// Implementations isolate their own I/O failures: a device that disappears
/// reports itself unavailable rather than throwing, so one dead USB port cannot
/// take lighting down on the others (CLAUDE.md, Hotplug).
class IRgbDevice
{
public:
    virtual ~IRgbDevice() = default;

    /// Stable identifier used to match against config entries.
    virtual const std::string& id() const = 0;

    /// Human-readable name for logs.
    virtual const std::string& name() const = 0;

    virtual std::size_t ledCount() const = 0;
    virtual Layout layout() const = 0;

    /// How this device reads the shared canvas.
    virtual Sampling sampling() const = 0;

    /// Where this device sits on the canvas.
    virtual CanvasRegion region() const = 0;

    /// Matrix dimensions. Both zero unless layout() is Matrix.
    virtual std::size_t width() const { return 0; }
    virtual std::size_t height() const { return 0; }

    /// Normalised canvas coordinate of LED `index`, for Point sampling.
    ///
    /// Only meaningful when sampling() is Point; other modes ignore per-LED
    /// position entirely.
    virtual void ledPosition(std::size_t index, float& x, float& y) const
    {
        (void)index;
        const CanvasRegion r = region();
        x = (r.x0 + r.x1) * 0.5f;
        y = (r.y0 + r.y1) * 0.5f;
    }

    /// Canvas position of a physical key, given a Windows virtual-key code.
    ///
    /// Only a keyboard can answer this. Returns false when the device has no
    /// such key, which is also how a non-keyboard opts out entirely.
    virtual bool keyPosition(int virtualKey, float& x, float& y) const
    {
        (void)virtualKey;
        (void)x;
        (void)y;
        return false;
    }

    /// Whether the device is currently usable. False after a failed write or
    /// while the device is unplugged.
    virtual bool available() const = 0;

    /// Try to (re)establish communication. Called on startup and after the
    /// device comes back. Returns whether the device is now usable.
    virtual bool connect() = 0;

    /// Drop any handles. Safe to call when already disconnected.
    virtual void disconnect() = 0;

    /// Re-check that this device is still real and still addressable.
    ///
    /// Called after a hotplug notification, including on devices that currently
    /// claim to be available. Some backends cannot detect their own staleness:
    /// a write through OpenRGB to a controller the server can no longer reach
    /// is accepted without error, so the device looks healthy while lighting
    /// nothing. Defaults to reconnecting only if already known to be down.
    virtual bool revalidate() { return available() ? true : connect(); }

    /// Push one frame. `colors` has exactly ledCount() entries.
    ///
    /// Returns false if the write failed, which marks the device unavailable;
    /// the engine will retry via connect() rather than giving up permanently.
    virtual bool present(std::span<const Rgb> colors) = 0;

    /// Hand the device back to whatever it does on its own, if it can. Called
    /// on shutdown so the lights are not left frozen on our last frame.
    virtual void releaseToHardware() {}
};

}  // namespace occam
