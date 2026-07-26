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

    /// Matrix dimensions. Both zero unless layout() is Matrix.
    virtual std::size_t width() const { return 0; }
    virtual std::size_t height() const { return 0; }

    /// Whether the device is currently usable. False after a failed write or
    /// while the device is unplugged.
    virtual bool available() const = 0;

    /// Try to (re)establish communication. Called on startup and after the
    /// device comes back. Returns whether the device is now usable.
    virtual bool connect() = 0;

    /// Drop any handles. Safe to call when already disconnected.
    virtual void disconnect() = 0;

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
