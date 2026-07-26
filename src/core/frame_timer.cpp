#include "core/frame_timer.hpp"

#include <windows.h>

#include <algorithm>
#include <thread>

namespace occam {
namespace {

constexpr int kMinRate = 1;
constexpr int kMaxRate = 240;

}  // namespace

FrameTimer::FrameTimer(int hz)
{
    // CREATE_WAITABLE_TIMER_HIGH_RESOLUTION needs Win10 1803; if it is not
    // available the call fails and we fall back to sleeping rather than
    // reaching for timeBeginPeriod, which would degrade the whole system.
    timer_ = CreateWaitableTimerExW(nullptr, nullptr,
                                    CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,
                                    TIMER_ALL_ACCESS);
    setRate(hz);
    reset();
}

FrameTimer::~FrameTimer()
{
    if (timer_ != nullptr)
        CloseHandle(timer_);
}

void FrameTimer::setRate(int hz)
{
    hz_ = std::clamp(hz, kMinRate, kMaxRate);
    period_ = std::chrono::nanoseconds(1'000'000'000LL / hz_);
}

void FrameTimer::reset()
{
    deadline_ = std::chrono::steady_clock::now();
}

void FrameTimer::waitForNextFrame()
{
    deadline_ += period_;

    const auto now = std::chrono::steady_clock::now();
    if (deadline_ <= now)
    {
        // We overran the budget. Skip forward rather than trying to catch up:
        // chasing missed deadlines would run frames back to back and turn a
        // transient stall into a burst of CPU.
        deadline_ = now;
        return;
    }

    const auto remaining = deadline_ - now;

    if (timer_ != nullptr)
    {
        // Negative due time means relative, in 100ns units.
        LARGE_INTEGER due{};
        due.QuadPart = -(remaining.count() / 100);
        if (due.QuadPart < 0
            && SetWaitableTimer(timer_, &due, 0, nullptr, nullptr, FALSE))
        {
            WaitForSingleObject(timer_, INFINITE);
            return;
        }
    }

    std::this_thread::sleep_for(remaining);
}

}  // namespace occam
