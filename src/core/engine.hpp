#pragma once

#include <memory>
#include <string>
#include <vector>

#include "core/canvas.hpp"
#include "core/config.hpp"
#include "core/device.hpp"
#include "core/effect.hpp"
#include "core/frame_timer.hpp"

namespace occam {

/// Per-device runtime state, kept beside the device rather than inside it so
/// the device implementations stay purely about I/O.
struct DeviceSlot
{
    std::unique_ptr<IRgbDevice> device;
    DeviceConfig config;

    /// Frame buffers, allocated once. The animation hot path must not allocate.
    std::vector<Rgb> frame;
    std::vector<Rgb> lastPresented;

    bool hasPresented = false;
    std::uint64_t writes = 0;
    std::uint64_t skipped = 0;

    /// Consecutive successful presents of the current frame.
    ///
    /// A static effect renders once, so without this a single dropped write
    /// would strand the device on the previous frame forever -- which is
    /// exactly how "Off" managed to leave devices partly lit.
    int settledWrites = 0;

    /// Deadline for this device's own fps cap, if it has one.
    std::chrono::steady_clock::time_point nextAllowedWrite{};
};

struct EngineStats
{
    std::uint64_t ticks = 0;
    std::uint64_t renders = 0;
    std::uint64_t idleTicks = 0;
    std::uint64_t writes = 0;
    std::uint64_t skippedWrites = 0;
};

/// Owns the animation state and pushes frames to every device.
///
/// One engine, one tick loop, one process (CLAUDE.md, Animation engine).
class Engine
{
public:
    explicit Engine(Config config);

    void addDevice(std::unique_ptr<IRgbDevice> device);

    /// Replace the active ambient effect. Resets the clock so a newly selected
    /// profile starts from its beginning rather than mid-animation.
    void setEffect(std::unique_ptr<IEffect> effect);

    const IEffect* effect() const { return effect_.get(); }
    const EngineStats& stats() const { return stats_; }
    const FrameTimer& timer() const { return timer_; }

    /// Run one iteration: render if needed, present to devices, then pace.
    void tick();

    /// Hand every device back to whatever it does on its own.
    void shutdown();

    std::size_t deviceCount() const { return slots_.size(); }
    const DeviceSlot& slot(std::size_t i) const { return slots_[i]; }

private:
    void renderCanvas(float t, float dt);

    /// Push the current canvas to every device.
    /// Returns true once every enabled device has settled on this frame.
    bool presentAll();
    void sample(const IRgbDevice& device, std::vector<Rgb>& out) const;

    Config config_;
    Canvas canvas_;
    std::unique_ptr<IEffect> effect_;
    std::vector<DeviceSlot> slots_;
    FrameTimer timer_;
    EngineStats stats_;

    std::chrono::steady_clock::time_point started_{};
    std::chrono::steady_clock::time_point lastRender_{};
    bool renderedOnce_ = false;

    /// Whether every device has confirmed the current frame. Cleared on every
    /// effect change so a new profile is always driven home.
    bool settled_ = false;
};

}  // namespace occam
