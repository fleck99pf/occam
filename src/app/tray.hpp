#pragma once

#include <atomic>
#include <chrono>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "core/engine.hpp"
#include "core/pins.hpp"
#include "preview_window.hpp"
#include "profiles.hpp"

namespace occam {

/// The tray-resident application.
///
/// A hidden window with a message pump on the main thread, and the engine on
/// its own thread. The split is not optional: WM_TIMER's ~15ms resolution
/// cannot hold 60fps, so the animation cannot live on the message loop.
///
/// The same window is what Phase 3 hangs WM_DEVICECHANGE off and what Raw Input
/// will use for WM_INPUT, which is why a tray icon and hotplug end up being the
/// same piece of infrastructure (CLAUDE.md, Phase 2 design).
class TrayApp
{
public:
    TrayApp();
    ~TrayApp();

    TrayApp(const TrayApp&) = delete;
    TrayApp& operator=(const TrayApp&) = delete;

    /// Create the window and tray icon. False if another instance is running.
    bool initialise(Engine& engine, const std::string& startProfile);

    /// Pump messages until the user exits. Returns the process exit code.
    int run();

private:
    static long long __stdcall windowProc(void* hwnd, unsigned msg,
                                          unsigned long long wparam,
                                          long long lparam);
    long long handleMessage(unsigned msg, unsigned long long wparam,
                            long long lparam);

    void showMenu();

    /// Append one profile's menu item -- label, colour chip, checked state --
    /// to `menu`. Used for the pinned block, the top level and each category,
    /// so a profile looks the same wherever it appears.
    void appendProfileItem(void* menu, std::size_t index);
    void selectProfile(std::size_t index);

    /// Pin or unpin a profile, persisting the result. A refusal because the
    /// list is full is reported with a balloon rather than ignored.
    void togglePin(std::size_t index);

    /// Write the active profile and the pins together. The only writer of the
    /// state file, so saving one can never drop the other.
    void saveState() const;

    /// Raise a notification balloon from the tray icon. `flags` is NIIF_*.
    void showBalloon(const wchar_t* text, unsigned long flags);

    /// Relaunch and exit. The replacement waits for this process to die before
    /// touching any devices, so the two never contend for the same handles.
    void restartSelf();
    void updateIcon();

    /// Add (or re-add) the notification icon. Idempotent, so it can be called
    /// again whenever Explorer recreates the taskbar.
    void addIcon();
    void buildSwatches();
    void onDeviceChange();

    /// Handle waking from sleep. Distinct from a hotplug: devices re-enumerate
    /// while suspended, so OpenRGB's handles go stale with no absent->present
    /// transition for us to notice, and the restart has to be unconditional.
    void onResume();
    /// `force` skips the rate limit, for a restart a person asked for.
    void restartOpenRgbAsync(const char* reason, bool force = false);

    /// Whether every OpenRGB-backed device that is physically present has
    /// actually been claimed by OpenRGB.
    ///
    /// Devices absent from the USB bus are not counted against it -- a keyboard
    /// switched away to another machine is not a fault, and treating it as one
    /// would restart the service forever.
    bool openRgbDevicesClaimed() const;
    void startEngineThread();
    void stopEngineThread();

    void* hwnd_ = nullptr;
    void* icon_ = nullptr;

    /// One colour chip per profile, for the menu. Built once and kept alive
    /// for the app's lifetime, since a menu bitmap must outlive the popup.
    std::vector<void*> swatches_;

    /// Same chips with a ring, for whichever profile is active.
    std::vector<void*> swatchesActive_;

    /// Small app mark shown beside the menu's title row.
    void* titleIcon_ = nullptr;
    void* singleInstanceMutex_ = nullptr;
    bool iconAdded_ = false;

    /// Explorer's "TaskbarCreated" broadcast, resolved at startup. Sent when
    /// the shell creates the taskbar -- at logon, and again after Explorer
    /// restarts. Without re-adding on this, the icon is gone for good.
    unsigned taskbarCreated_ = 0;
    bool traceInput_ = false;

    /// Whether each OpenRGB-backed device was on the USB bus last time we
    /// looked. A restart is triggered by an absent->present transition, not by
    /// any USB event: WM_DEVICECHANGE fires for every stick and dock, and
    /// bouncing a system service on all of them would be indefensible.
    bool ornataPresent_ = false;
    bool basiliskPresent_ = false;
    bool serviceControllable_ = false;
    std::chrono::steady_clock::time_point lastServiceRestart_{};

    /// Bumped on every WM_DEVICECHANGE. A KVM switch enumerates its interfaces
    /// in stages rather than at one instant, so the restart thread watches this
    /// stop moving before acting -- restarting OpenRGB partway through
    /// enumeration is what leaves it permanently missing a device.
    std::atomic<unsigned> deviceChangeSeq_{0};

    /// One restart sequence at a time. Verification made the sequence long
    /// enough to outlive the throttle below, so without this a second device
    /// arriving mid-recovery would start a rival thread restarting the same
    /// service underneath the first.
    std::atomic<bool> restartInFlight_{false};
    unsigned long long keysSeen_ = 0;

    /// Live view of the canvas and every device's frame. Created only when
    /// first opened, and it leaves the engine publishing nothing while shut.
    PreviewWindow preview_;

    Engine* engine_ = nullptr;
    std::thread engineThread_;
    std::atomic<bool> running_{false};

    /// Set by the UI thread, consumed by the engine thread.
    std::atomic<std::size_t> pendingProfile_{0};
    std::size_t activeProfile_ = 0;

    /// Pinned favourites, shown above the categories. UI thread only.
    PinList pins_;
};

}  // namespace occam
