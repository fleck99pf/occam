#pragma once

#include <chrono>

namespace occam {

/// Paces a loop to a target rate without busy-waiting.
///
/// Two things matter here, and they are different problems:
///
/// **Accuracy.** A plain `sleep_for(16ms)` overshoots badly, because Windows'
/// default timer quantum is ~15.6ms. This uses a high-resolution waitable timer
/// (`CREATE_WAITABLE_TIMER_HIGH_RESOLUTION`, Win10 1803+), which gets
/// sub-millisecond expiry for this one timer object *without* touching the
/// global timer rate. That distinction is the whole point: `timeBeginPeriod(1)`
/// would also fix the accuracy, but it raises the platform interrupt rate for
/// the entire system, costing power and keeping CPUs out of deep sleep states.
/// A process that runs 24/7 has no business doing that.
///
/// **Drift.** Sleeping a fixed duration each iteration adds the frame's own
/// work on top of the sleep, so the real rate is always below target. This
/// sleeps until the next *deadline* instead, so frame cost is absorbed rather
/// than accumulated.
class FrameTimer
{
public:
    explicit FrameTimer(int hz = 60);
    ~FrameTimer();

    FrameTimer(const FrameTimer&) = delete;
    FrameTimer& operator=(const FrameTimer&) = delete;

    /// Whether a high-resolution timer was actually obtained. False falls back
    /// to sleeping, which still works but paces less accurately.
    bool isHighResolution() const { return timer_ != nullptr; }

    void setRate(int hz);
    int rate() const { return hz_; }

    /// Start the deadline sequence from now. Call before the first frame, and
    /// after any long pause, so the loop does not try to catch up on time it
    /// deliberately spent idle.
    void reset();

    /// Sleep until the next frame deadline.
    void waitForNextFrame();

private:
    void* timer_ = nullptr;
    int hz_ = 60;
    std::chrono::nanoseconds period_{};
    std::chrono::steady_clock::time_point deadline_{};
};

}  // namespace occam
