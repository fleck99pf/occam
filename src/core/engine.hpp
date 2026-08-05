#pragma once

#include <memory>
#include <atomic>
#include <mutex>
#include <string>
#include <vector>

#include "core/canvas.hpp"
#include "core/config.hpp"
#include "core/device.hpp"
#include "core/effects/effect.hpp"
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

    /// Earliest time to retry connecting. Reconnection enumerates USB, which is
    /// far too expensive to attempt every tick -- and polling for a device is
    /// exactly what WM_DEVICECHANGE exists to avoid.
    std::chrono::steady_clock::time_point nextReconnect{};
    int reconnectFailures = 0;
};

/// One device's LEDs, copied for a reader on another thread.
struct DeviceSnapshot
{
    std::string name;
    std::vector<Rgb> leds;

    /// Matrix dimensions, or 0 when the device has no meaningful geometry and
    /// its LEDs should just be shown as a row.
    std::size_t width = 0;
    std::size_t height = 0;

    Sampling sampling = Sampling::Point;
    bool available = false;
};

struct EngineStats
{
    std::uint64_t ticks = 0;
    std::uint64_t renders = 0;
    std::uint64_t idleTicks = 0;
    std::uint64_t writes = 0;
    std::uint64_t skippedWrites = 0;
};

/// A consistent copy of what the engine is doing, for the preview window.
///
/// The render thread owns the canvas and every device's last frame, so the UI
/// thread cannot read them directly. This is published under a lock instead,
/// and only while something is actually watching.
struct EngineSnapshot
{
    Canvas canvas{1, 1};
    std::vector<DeviceSnapshot> devices;
    EngineStats stats;
    std::string effectName;
    int tickHz = 0;
    bool reactiveActive = false;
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

    /// Something was plugged in or removed. Clears reconnect backoff so the
    /// next tick retries immediately, rather than waiting out a timer.
    ///
    /// Called from the UI thread on WM_DEVICECHANGE: the notification is what
    /// makes long backoff intervals acceptable in the first place.
    void notifyDeviceChange();

    /// Report a physical key transition. Called from the UI thread; the render
    /// thread drains the resulting keypresses.
    ///
    /// Callers forward every make and break they see; this decides what counts
    /// as a keypress. Only the up-to-down edge does -- auto-repeat is filtered
    /// here so the rule holds for every input source rather than for whichever
    /// one remembered to implement it. Returns whether the event became a
    /// keypress, which is only of interest to input tracing.
    ///
    /// Takes a virtual-key code only so it can be resolved to a position by
    /// whichever attached device owns that key. Nothing downstream ever sees
    /// the key again -- it becomes a coordinate immediately.
    bool postKey(int virtualKey, bool pressed);

    /// Hand every device back to whatever it does on its own.
    void shutdown();

    /// Start or stop publishing snapshots. Off by default, and off costs a
    /// single relaxed atomic load per tick -- the animation loop must not pay
    /// for a window nobody has open.
    void setSnapshotEnabled(bool on) { snapshotEnabled_.store(on); }

    /// Take the most recent snapshot. False until one has been published.
    bool copySnapshot(EngineSnapshot& out) const;

    std::size_t deviceCount() const { return slots_.size(); }
    const DeviceSlot& slot(std::size_t i) const { return slots_[i]; }
    DeviceSlot& slot(std::size_t i) { return slots_[i]; }

private:
    void renderCanvas(float t, float dt);
    void renderReactive(float t);
    bool resolveKey(int virtualKey, float& x, float& y) const;

    /// Push the current canvas to every device.
    /// Returns true once every enabled device has settled on this frame.
    bool presentAll();
    void sample(const Canvas& canvas, const IRgbDevice& device,
                std::vector<Rgb>& out) const;

    /// One live keypress reaction.
    struct Splash
    {
        float x = 0.0f;
        float y = 0.0f;
        float born = 0.0f;
    };

    Config config_;
    Canvas canvas_;      ///< Ambient base layer.
    Canvas reactive_;    ///< Keypress layer, composited on top.
    Canvas composed_;    ///< canvas_ + reactive_, for reactive-participating devices.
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

    /// Keys arrive on the UI thread and are consumed on the render thread. The
    /// raw-input handler must not block, so it only appends under a brief lock.
    mutable std::mutex inputMutex_;
    std::vector<int> pendingKeys_;

    /// Which keys are currently held, so auto-repeat can be discarded. Held
    /// state only -- never a history, and never identity.
    bool keyHeld_[256] = {};
    std::atomic<bool> deviceChangePending_{false};
    std::vector<Splash> splashes_;
    bool reactiveActive_ = false;

    /// Published state for the preview window, and the lock the UI thread
    /// takes to read it. Refreshed well below the tick rate: a person watching
    /// a window cannot see 60fps of it, and copying every frame would put real
    /// work in the hot path for no visible gain.
    void publishSnapshot(std::chrono::steady_clock::time_point now);

    std::atomic<bool> snapshotEnabled_{false};
    mutable std::mutex snapshotMutex_;
    EngineSnapshot snapshot_;
    bool snapshotValid_ = false;
    std::chrono::steady_clock::time_point lastSnapshot_{};
};

}  // namespace occam
