#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "core/device.hpp"

namespace occam {

/// Per-device settings. `id` matches IRgbDevice::id().
struct DeviceConfig
{
    std::string id;
    bool enabled = true;
    Participation participation;

    /// Upper bound on frames pushed to this device, per second.
    ///
    /// Not every device tolerates the ambient tick rate: monitor lighting over
    /// HID is typically rate-limited, and pushing 60fps at it risks lag or
    /// flicker. Zero means "no limit beyond the engine's own tick".
    int maxFps = 0;

    /// Scales every colour written to this device, so one device can be dimmed
    /// without changing the effect.
    float brightness = 1.0f;
};

enum class AmbientEffect
{
    Rainbow,    ///< Hue sweep, shared phase across devices.
    Breathing,  ///< Single hue, brightness sine.
};

struct Config
{
    /// Engine tick rate. Capped rather than free-running (CLAUDE.md,
    /// Efficiency guardrails).
    int tickHz = 60;

    AmbientEffect ambient = AmbientEffect::Rainbow;

    /// Seconds for one full cycle of the ambient effect.
    float ambientPeriod = 12.0f;

    /// Global multiplier applied on top of each device's own brightness.
    float brightness = 1.0f;

    std::string openRgbHost = "127.0.0.1";
    std::uint16_t openRgbPort = 6742;

    /// Devices in config-file order. Absent devices simply are not driven.
    std::vector<DeviceConfig> devices;

    /// Look up by device id; returns nullptr when the device is not configured.
    const DeviceConfig* find(const std::string& id) const;

    /// The built-in defaults, matching the hardware inventory in CLAUDE.md.
    static Config defaults();
};

/// Default config location: %PROGRAMDATA%\occam\config.json.
///
/// Machine-wide rather than per-user, because the controller runs from a
/// Scheduled Task and its settings describe the hardware on this desk rather
/// than a person's preferences. Per-user UI state lives separately in
/// %APPDATA% -- see AppState.
std::string defaultConfigPath();

/// Load config from `path`. On failure returns false with a reason in `error`.
///
/// A missing file is not an error: it yields defaults, with `usedDefaults` set,
/// so a fresh install runs without one.
bool loadConfig(const std::string& path, Config& out, std::string& error,
                bool* usedDefaults = nullptr);

/// Parse config from text already in memory. Exposed for testing.
bool parseConfig(const std::string& text, Config& out, std::string& error);

/// Serialise `config` as JSON, so a default file can be written out for editing.
std::string toJson(const Config& config);

}  // namespace occam
