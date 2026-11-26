#include "tray.hpp"

#include "app_state.hpp"
#include "openrgb_service.hpp"

#include "core/win_hid.hpp"

#include <windows.h>

#include <shellapi.h>

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

namespace occam {
namespace {

constexpr wchar_t kWindowClass[] = L"OccamTrayWindow";
constexpr wchar_t kMutexName[] = L"Local\\OccamSingleInstance";
constexpr UINT WM_TRAY = WM_APP + 1;

/// Posted by the restart thread when its sequence finishes, so the balloon is
/// raised on the UI thread rather than from a detached worker.
constexpr UINT WM_RESTART_DONE = WM_APP + 2;

constexpr UINT kMenuBase = 1000;
constexpr UINT kMenuExit = 900;
constexpr UINT kMenuRestart = 901;
constexpr UINT kMenuRestartOpenRgb = 902;
constexpr UINT kMenuPreview = 903;
constexpr UINT kMenuPinToggle = 904;

std::wstring widen(const char* text)
{
    return std::wstring(text, text + std::strlen(text));
}

/// Build the tray icon: the RGB aperture ring, with the active profile's colour
/// as a swatch at its centre.
///
/// The ring stays the same in every profile, because it is the application's
/// identity and recolouring it would make the app look like a different one
/// each time you switched. The profile is carried by the centre swatch instead,
/// and the same swatch appears beside each name in the menu so the association
/// is learnable rather than something you have to remember.
HICON buildIcon(Rgb accent, int size)
{
    const int super = 4;  // supersample factor, for smooth edges
    const int hi = size * super;
    const double centre = (hi - 1) / 2.0;
    const double outer = hi * 0.46;
    const double inner = hi * 0.27;
    const double gapCentre = 215.0 * 3.14159265358979 / 180.0;
    const double gapHalf = 34.0 * 3.14159265358979 / 180.0;

    // The swatch is generously sized: at 16px a small dot reads as noise, so it
    // takes the whole aperture rather than floating inside it.
    const double swatch = inner * 0.86;

    const std::size_t pixelCount = static_cast<std::size_t>(size) * size;
    std::vector<double> coverage(pixelCount, 0.0);
    std::vector<double> sumR(pixelCount, 0.0);
    std::vector<double> sumG(pixelCount, 0.0);
    std::vector<double> sumB(pixelCount, 0.0);

    for (int sy = 0; sy < hi; ++sy)
    {
        const double dy = sy - centre;
        for (int sx = 0; sx < hi; ++sx)
        {
            const double dx = sx - centre;
            const double radius = std::sqrt(dx * dx + dy * dy);
            const std::size_t index =
                static_cast<std::size_t>(sy / super) * size + (sx / super);

            double r = 0.0;
            double g = 0.0;
            double b = 0.0;

            if (radius <= swatch)
            {
                r = accent.r / 255.0;
                g = accent.g / 255.0;
                b = accent.b / 255.0;
            }
            else if (radius >= inner && radius <= outer)
            {
                double angle = std::atan2(dy, dx);
                if (angle < 0.0)
                    angle += 2.0 * 3.14159265358979;
                const double delta = std::fabs(
                    std::fmod(angle - gapCentre + 3.0 * 3.14159265358979,
                              2.0 * 3.14159265358979)
                    - 3.14159265358979);
                if (delta < gapHalf)
                    continue;

                const double mid = (inner + outer) * 0.5;
                const double edge =
                    1.0 - std::fabs(radius - mid) / ((outer - inner) * 0.5);
                const double glow = 0.55 + 0.45 * (edge > 0.0 ? edge : 0.0);

                // Hue sweeps around the ring, matching the static app icon.
                const double hue =
                    std::fmod(angle / (2.0 * 3.14159265358979) + 0.55, 1.0);
                const Rgb ring = fromHsv(static_cast<float>(hue), 0.85f, 1.0f);
                r = ring.r / 255.0 * glow;
                g = ring.g / 255.0 * glow;
                b = ring.b / 255.0 * glow;
            }
            else
            {
                continue;
            }

            coverage[index] += 1.0;
            sumR[index] += r;
            sumG[index] += g;
            sumB[index] += b;
        }
    }

    BITMAPV5HEADER header{};
    header.bV5Size = sizeof(header);
    header.bV5Width = size;
    header.bV5Height = -size;  // top-down
    header.bV5Planes = 1;
    header.bV5BitCount = 32;
    header.bV5Compression = BI_BITFIELDS;
    header.bV5RedMask = 0x00FF0000;
    header.bV5GreenMask = 0x0000FF00;
    header.bV5BlueMask = 0x000000FF;
    header.bV5AlphaMask = 0xFF000000;

    void* bits = nullptr;
    HDC screen = GetDC(nullptr);
    HBITMAP color = CreateDIBSection(screen, reinterpret_cast<BITMAPINFO*>(&header),
                                     DIB_RGB_COLORS, &bits, nullptr, 0);
    ReleaseDC(nullptr, screen);
    if (color == nullptr || bits == nullptr)
        return nullptr;

    const double samples = static_cast<double>(super) * super;
    auto* pixels = static_cast<std::uint32_t*>(bits);
    for (std::size_t i = 0; i < coverage.size(); ++i)
    {
        if (coverage[i] <= 0.0)
        {
            pixels[i] = 0;
            continue;
        }
        const double alpha = coverage[i] / samples;

        // Premultiply: layered tray rendering expects it, and skipping it makes
        // antialiased edges fringe against dark taskbars. Colour is averaged
        // over covered subsamples only, so edges keep their hue rather than
        // being dragged toward black.
        const auto channel = [&](double sum) {
            const double v = sum / coverage[i] * alpha;
            return static_cast<std::uint32_t>(
                (v > 1.0 ? 1.0 : v) * 255.0 + 0.5);
        };
        pixels[i] = (static_cast<std::uint32_t>(alpha * 255.0 + 0.5) << 24)
                  | (channel(sumR[i]) << 16)
                  | (channel(sumG[i]) << 8)
                  | channel(sumB[i]);
    }

    HBITMAP mask = CreateBitmap(size, size, 1, 1, nullptr);

    ICONINFO info{};
    info.fIcon = TRUE;
    info.hbmColor = color;
    info.hbmMask = mask;
    HICON icon = CreateIconIndirect(&info);

    DeleteObject(color);
    DeleteObject(mask);
    return icon;
}

/// A small rounded colour chip for a menu item, matching the tray icon's centre
/// swatch so the two are recognisably the same thing.
HBITMAP buildSwatch(Rgb color, int size, bool active)
{
    BITMAPV5HEADER header{};
    header.bV5Size = sizeof(header);
    header.bV5Width = size;
    header.bV5Height = -size;  // top-down
    header.bV5Planes = 1;
    header.bV5BitCount = 32;
    header.bV5Compression = BI_BITFIELDS;
    header.bV5RedMask = 0x00FF0000;
    header.bV5GreenMask = 0x0000FF00;
    header.bV5BlueMask = 0x000000FF;
    header.bV5AlphaMask = 0xFF000000;

    void* bits = nullptr;
    HDC screen = GetDC(nullptr);
    HBITMAP bitmap = CreateDIBSection(screen, reinterpret_cast<BITMAPINFO*>(&header),
                                      DIB_RGB_COLORS, &bits, nullptr, 0);
    ReleaseDC(nullptr, screen);
    if (bitmap == nullptr || bits == nullptr)
        return nullptr;

    const int super = 4;
    const double centre = (size - 1) / 2.0;
    const double radius = size * 0.40;
    auto* pixels = static_cast<std::uint32_t*>(bits);

    for (int y = 0; y < size; ++y)
    {
        for (int x = 0; x < size; ++x)
        {
            int hits = 0;
            for (int sy = 0; sy < super; ++sy)
            {
                for (int sx = 0; sx < super; ++sx)
                {
                    const double px = x + (sx + 0.5) / super - 0.5;
                    const double py = y + (sy + 0.5) / super - 0.5;
                    const double dx = px - centre;
                    const double dy = py - centre;
                    if (std::sqrt(dx * dx + dy * dy) <= radius)
                        ++hits;
                }
            }
            double alpha = static_cast<double>(hits) / (super * super);

            // The active profile's chip gets a ring around it. Setting hbmpItem
            // puts the swatch in the very gutter Windows draws the check mark
            // in, so MF_CHECKED becomes invisible -- the indicator has to live
            // inside the bitmap instead.
            if (active)
            {
                const double dx = x + 0.5 - centre;
                const double dy = y + 0.5 - centre;
                const double d = std::sqrt(dx * dx + dy * dy);
                const double ringInner = size * 0.44;
                const double ringOuter = size * 0.50;
                if (d >= ringInner && d <= ringOuter)
                    alpha = 1.0;
            }
            const auto channel = [&](std::uint8_t c) {
                return static_cast<std::uint32_t>(c / 255.0 * alpha * 255.0 + 0.5);
            };
            pixels[static_cast<std::size_t>(y) * size + x] =
                (static_cast<std::uint32_t>(alpha * 255.0 + 0.5) << 24)
                | (channel(color.r) << 16)
                | (channel(color.g) << 8)
                | channel(color.b);
        }
    }
    return bitmap;
}

/// The RGB ring on its own, for the menu's title row.
HBITMAP buildRingBitmap(int size)
{
    BITMAPV5HEADER header{};
    header.bV5Size = sizeof(header);
    header.bV5Width = size;
    header.bV5Height = -size;
    header.bV5Planes = 1;
    header.bV5BitCount = 32;
    header.bV5Compression = BI_BITFIELDS;
    header.bV5RedMask = 0x00FF0000;
    header.bV5GreenMask = 0x0000FF00;
    header.bV5BlueMask = 0x000000FF;
    header.bV5AlphaMask = 0xFF000000;

    void* bits = nullptr;
    HDC screen = GetDC(nullptr);
    HBITMAP bitmap = CreateDIBSection(screen, reinterpret_cast<BITMAPINFO*>(&header),
                                      DIB_RGB_COLORS, &bits, nullptr, 0);
    ReleaseDC(nullptr, screen);
    if (bitmap == nullptr || bits == nullptr)
        return nullptr;

    const int super = 4;
    const double centre = (size - 1) / 2.0;
    const double outer = size * 0.46;
    const double inner = size * 0.26;
    const double gapCentre = 215.0 * 3.14159265358979 / 180.0;
    const double gapHalf = 34.0 * 3.14159265358979 / 180.0;
    auto* pixels = static_cast<std::uint32_t*>(bits);

    for (int y = 0; y < size; ++y)
    {
        for (int x = 0; x < size; ++x)
        {
            double cover = 0.0;
            double sr = 0.0;
            double sg = 0.0;
            double sb = 0.0;
            for (int sy = 0; sy < super; ++sy)
            {
                for (int sx = 0; sx < super; ++sx)
                {
                    const double dx = x + (sx + 0.5) / super - 0.5 - centre;
                    const double dy = y + (sy + 0.5) / super - 0.5 - centre;
                    const double radius = std::sqrt(dx * dx + dy * dy);
                    if (radius < inner || radius > outer)
                        continue;
                    double angle = std::atan2(dy, dx);
                    if (angle < 0.0)
                        angle += 2.0 * 3.14159265358979;
                    const double delta = std::fabs(
                        std::fmod(angle - gapCentre + 3.0 * 3.14159265358979,
                                  2.0 * 3.14159265358979) - 3.14159265358979);
                    if (delta < gapHalf)
                        continue;
                    const double hue =
                        std::fmod(angle / (2.0 * 3.14159265358979) + 0.55, 1.0);
                    const Rgb ring = fromHsv(static_cast<float>(hue), 0.85f, 1.0f);
                    cover += 1.0;
                    sr += ring.r / 255.0;
                    sg += ring.g / 255.0;
                    sb += ring.b / 255.0;
                }
            }

            const std::size_t index = static_cast<std::size_t>(y) * size + x;
            if (cover <= 0.0)
            {
                pixels[index] = 0;
                continue;
            }
            const double alpha = cover / (super * super);
            const auto channel = [&](double sum) {
                return static_cast<std::uint32_t>(sum / cover * alpha * 255.0 + 0.5);
            };
            pixels[index] = (static_cast<std::uint32_t>(alpha * 255.0 + 0.5) << 24)
                          | (channel(sr) << 16) | (channel(sg) << 8) | channel(sb);
        }
    }
    return bitmap;
}

NOTIFYICONDATAW makeNotifyData(HWND hwnd)
{
    NOTIFYICONDATAW data{};
    data.cbSize = sizeof(data);
    data.hWnd = hwnd;
    data.uID = 1;
    return data;
}

}  // namespace

TrayApp::TrayApp() = default;

TrayApp::~TrayApp()
{
    // Before the engine thread stops, so nothing is still asking it for
    // snapshots while it is being torn down.
    preview_.destroy();
    stopEngineThread();

    if (iconAdded_ && hwnd_ != nullptr)
    {
        NOTIFYICONDATAW data = makeNotifyData(static_cast<HWND>(hwnd_));
        Shell_NotifyIconW(NIM_DELETE, &data);
    }
    if (icon_ != nullptr)
        DestroyIcon(static_cast<HICON>(icon_));
    for (void* swatch : swatches_)
        if (swatch != nullptr)
            DeleteObject(static_cast<HBITMAP>(swatch));
    for (void* swatch : swatchesActive_)
        if (swatch != nullptr)
            DeleteObject(static_cast<HBITMAP>(swatch));
    if (titleIcon_ != nullptr)
        DeleteObject(static_cast<HBITMAP>(titleIcon_));
    if (hwnd_ != nullptr)
        DestroyWindow(static_cast<HWND>(hwnd_));
    if (singleInstanceMutex_ != nullptr)
        CloseHandle(singleInstanceMutex_);
}

bool TrayApp::initialise(Engine& engine, const std::string& startProfile)
{
    engine_ = &engine;
    preview_.attach(engine);

    // One instance only: two engines fighting over the same devices would look
    // like flicker and be miserable to diagnose.
    singleInstanceMutex_ = CreateMutexW(nullptr, TRUE, kMutexName);
    if (singleInstanceMutex_ == nullptr || GetLastError() == ERROR_ALREADY_EXISTS)
        return false;

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    // tray.hpp deliberately keeps windows.h out of its interface, so the static
    // proc is declared with equivalent plain types. On x64 the signatures are
    // ABI-identical -- every parameter is pointer-sized and __stdcall is the
    // only convention -- so the cast is safe rather than merely convenient.
    wc.lpfnWndProc = reinterpret_cast<WNDPROC>(&TrayApp::windowProc);
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = kWindowClass;
    RegisterClassExW(&wc);

    // A real (if never shown) window rather than HWND_MESSAGE: message-only
    // windows do not receive the broadcast WM_DEVICECHANGE that Phase 3 needs.
    hwnd_ = CreateWindowExW(0, kWindowClass, L"occam", 0, 0, 0, 0, 0,
                            nullptr, nullptr, wc.hInstance, this);
    if (hwnd_ == nullptr)
        return false;

    // Raw Input, deliberately not WH_KEYBOARD_LL. A low-level hook sits in the
    // input path, can add latency if it stalls, and reads as a keylogger to
    // antivirus heuristics -- unacceptable for something that runs at logon
    // forever. INPUTSINK observes without intercepting and without focus.
    RAWINPUTDEVICE rid{};
    rid.usUsagePage = 0x01;  // generic desktop
    rid.usUsage = 0x06;      // keyboard
    rid.dwFlags = RIDEV_INPUTSINK;
    rid.hwndTarget = static_cast<HWND>(hwnd_);
    if (!RegisterRawInputDevices(&rid, 1, sizeof(rid)))
    {
        // Not fatal: ambient effects still run, only reactivity is lost. Say so
        // rather than leaving the user wondering why nothing responds.
        std::printf("warning: could not register for raw keyboard input "
                    "(error %lu); reactivity disabled\n", GetLastError());
    }

    // OCCAM_DEBUG_INPUT=1 traces keypresses reaching the engine, which is how
    // "is it broken or just subtle?" gets answered without guessing.
    size_t len = 0;
    char value[8] = {};
    traceInput_ = getenv_s(&len, value, sizeof(value), "OCCAM_DEBUG_INPUT") == 0
                  && len > 1 && value[0] == '1';

    activeProfile_ = profileIndex(startProfile.c_str());
    pendingProfile_.store(activeProfile_);

    // Unknown ids are dropped here rather than in AppState: a profile renamed
    // or removed between versions should simply fall out of the favourites.
    pins_ = PinList::fromIds(AppState::load().pinned,
                             [](const std::string& id) { return hasProfile(id.c_str()); });
    engine_->setEffect(profiles()[activeProfile_].create());

    ornataPresent_ = !hid::enumerate(0x1532, 0x025D).empty();
    basiliskPresent_ = !hid::enumerate(0x1532, 0x0099).empty();
    serviceControllable_ = openrgb_service::canControl();
    std::printf("  OpenRGB service restart on hotplug: %s\n",
                serviceControllable_ ? "available"
                                     : "UNAVAILABLE (needs elevation)");

    buildSwatches();
    updateIcon();

    // Explorer sends this when it creates the taskbar: once at logon, and
    // again every time it restarts. Both matter here. We start from a logon
    // Scheduled Task, which can easily win the race against the shell -- and
    // an Explorer restart otherwise destroys the icon permanently, leaving the
    // process running with no way to reach it.
    taskbarCreated_ = RegisterWindowMessageW(L"TaskbarCreated");

    // The task runs with highest privileges, so this window is high integrity
    // while Explorer is medium. UIPI drops the broadcast on the floor unless
    // it is allowed through explicitly -- which makes this failure specific to
    // the installed configuration and invisible when running unelevated.
    if (taskbarCreated_ != 0)
        ChangeWindowMessageFilterEx(static_cast<HWND>(hwnd_), taskbarCreated_,
                                    MSGFLT_ALLOW, nullptr);

    addIcon();

    startEngineThread();
    return true;
}

void TrayApp::addIcon()
{
    if (hwnd_ == nullptr)
        return;

    NOTIFYICONDATAW data = makeNotifyData(static_cast<HWND>(hwnd_));
    data.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    data.uCallbackMessage = WM_TRAY;
    data.hIcon = static_cast<HICON>(icon_);
    const std::string tip = std::string("occam - ") + profiles()[activeProfile_].label;
    MultiByteToWideChar(CP_UTF8, 0, tip.c_str(), -1, data.szTip, 128);

    // NIM_ADD fails if the icon is somehow still registered; removing first
    // makes re-adding after a shell restart reliable rather than a coin toss.
    Shell_NotifyIconW(NIM_DELETE, &data);
    iconAdded_ = Shell_NotifyIconW(NIM_ADD, &data) != FALSE;
}

void TrayApp::buildSwatches()
{
    const int size = GetSystemMetrics(SM_CXMENUCHECK);
    for (const Profile& profile : profiles())
    {
        const Rgb accent = profile.create()->accent();
        swatches_.push_back(buildSwatch(accent, size, false));
        swatchesActive_.push_back(buildSwatch(accent, size, true));
    }

    // The menu title carries the app's own ring mark rather than a profile
    // colour, since it identifies the application, not the current state.
    titleIcon_ = buildRingBitmap(size);
}

void TrayApp::updateIcon()
{
    const Rgb accent = profiles()[activeProfile_].create()->accent();
    HICON fresh = buildIcon(accent, GetSystemMetrics(SM_CXSMICON));
    if (fresh == nullptr)
        return;

    HICON previous = static_cast<HICON>(icon_);
    icon_ = fresh;

    if (iconAdded_ && hwnd_ != nullptr)
    {
        NOTIFYICONDATAW data = makeNotifyData(static_cast<HWND>(hwnd_));
        data.uFlags = NIF_ICON | NIF_TIP;
        data.hIcon = fresh;
        const std::string tip = std::string("occam - ") + profiles()[activeProfile_].label;
        MultiByteToWideChar(CP_UTF8, 0, tip.c_str(), -1, data.szTip, 128);
        Shell_NotifyIconW(NIM_MODIFY, &data);
    }

    if (previous != nullptr)
        DestroyIcon(previous);
}

bool TrayApp::openRgbDevicesClaimed() const
{
    if (engine_ == nullptr)
        return true;

    // The two devices OpenRGB drives for us, with the PID that says whether the
    // hardware is actually here. The soundbar is deliberately absent: we drive
    // it over HID ourselves, so its state says nothing about OpenRGB.
    struct Expected
    {
        const char* id;
        std::uint16_t pid;
    };
    static constexpr Expected kExpected[] = {
        {"ornata_v2", 0x025D},
        {"basilisk_v3", 0x0099},
    };

    for (const Expected& expected : kExpected)
    {
        for (std::size_t i = 0; i < engine_->deviceCount(); ++i)
        {
            const DeviceSlot& slot = engine_->slot(i);
            if (slot.config.id != expected.id || !slot.config.enabled)
                continue;

            // Not plugged in is not a fault. Switched away on the KVM is the
            // ordinary state here, and counting it as failure would restart
            // the service in a loop for as long as the machine sat unused.
            if (hid::enumerate(0x1532, expected.pid).empty())
                continue;

            if (!slot.device->available())
                return false;
        }
    }
    return true;
}

void TrayApp::onDeviceChange()
{
    if (engine_ == nullptr)
        return;

    deviceChangeSeq_.fetch_add(1);

    // Always let the engine re-check; that part is cheap and covers the
    // soundbar, which we drive ourselves and which recovers on its own.
    engine_->notifyDeviceChange();

    // OpenRGB is the one that cannot recover. It opens handles at detection and
    // never re-detects, so after a KVM switch it holds a dead handle while
    // still listing the controller -- writes succeed and light nothing. There
    // is no way to detect that through the SDK, so the trigger has to be the
    // observable event instead: one of its devices reappearing on the USB bus.
    const bool ornata =
        !hid::enumerate(0x1532, 0x025D).empty();
    const bool basilisk =
        !hid::enumerate(0x1532, 0x0099).empty();

    const bool arrived = (ornata && !ornataPresent_) || (basilisk && !basiliskPresent_);
    ornataPresent_ = ornata;
    basiliskPresent_ = basilisk;

    if (!arrived)
        return;

    if (!serviceControllable_)
    {
        std::printf("[openrgb] %s returned, but this process cannot restart the "
                    "OpenRGB service (not elevated). Its lighting will stay dead "
                    "until the service is restarted by hand.\n",
                    ornata ? "keyboard" : "mouse");
        std::fflush(stdout);
        return;
    }

    restartOpenRgbAsync("device returned");
}

void TrayApp::onResume()
{
    if (engine_ == nullptr)
        return;

    std::printf("[power] resumed from sleep\n");
    std::fflush(stdout);

    // Presence tracking is meaningless across a suspend: the devices were here
    // before and are here after, so nothing looks like an arrival even though
    // every handle in the system was torn down and rebuilt while we slept.
    // Reseed it, then restart unconditionally rather than waiting for a
    // transition that will never come.
    ornataPresent_ = !hid::enumerate(0x1532, 0x025D).empty();
    basiliskPresent_ = !hid::enumerate(0x1532, 0x0099).empty();

    engine_->notifyDeviceChange();

    if (serviceControllable_)
    {
        restartOpenRgbAsync("resumed from sleep");
    }
    else
    {
        std::printf("[power] cannot restart the OpenRGB service (not elevated); "
                    "keyboard and mouse lighting may need it restarted by hand\n");
        std::fflush(stdout);
    }
}

void TrayApp::restartOpenRgbAsync(const char* reason, bool force)
{
    // Throttle hard. A restart takes seconds and drops all OpenRGB lighting
    // while it runs, and a device that bounces must not put us in a loop.
    const auto now = std::chrono::steady_clock::now();
    if (!force && lastServiceRestart_.time_since_epoch().count() != 0
        && now - lastServiceRestart_ < std::chrono::seconds(30))
    {
        std::printf("[openrgb] %s, but a restart ran recently; skipping\n", reason);
        std::fflush(stdout);
        return;
    }
    lastServiceRestart_ = now;

    if (restartInFlight_.exchange(true))
    {
        std::printf("[openrgb] %s, but a restart is already in progress\n", reason);
        std::fflush(stdout);
        return;
    }

    // Off the message thread: this blocks for seconds, and a stalled message
    // loop means a frozen tray icon and a system that thinks we have hung.
    const std::string why = reason;
    std::thread([this, why, force] {
        // Let the bus settle first. "Present on USB" is not "ready to be
        // claimed": a KVM switch brings the composite device, its interfaces
        // and its HID collections up in stages over a second or more. The
        // original code restarted on the first notification, which raced the
        // tail of that -- and because OpenRGB detects hardware once at startup
        // and never again, a service that comes up too early is *permanently*
        // missing the device. Observed 2026-08-03: the mouse was claimed, the
        // keyboard was not, and lighting stayed dead for 41 minutes.
        unsigned seen = deviceChangeSeq_.load();
        for (int quiet = 0; quiet < 12; ++quiet)
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(700));
            const unsigned now = deviceChangeSeq_.load();
            if (now == seen)
                break;
            seen = now;
        }

        // Restart, then confirm it worked, and try again if it did not.
        // Verification is the part that makes this converge: any restart can
        // lose the race on a slower device or a busier machine, and without
        // checking, the failure is silent and permanent.
        constexpr int kMaxAttempts = 3;
        bool ok = false;
        for (int attempt = 1; attempt <= kMaxAttempts; ++attempt)
        {
            std::printf("[openrgb] %s; restarting the service (attempt %d/%d)\n",
                        why.c_str(), attempt, kMaxAttempts);
            std::fflush(stdout);

            std::string error;
            if (!openrgb_service::restart(error))
            {
                std::printf("[openrgb] restart failed: %s\n", error.c_str());
                std::fflush(stdout);
                break;   // not a race we can win by retrying
            }

            // Detection takes several seconds and is not observable directly,
            // so re-resolve periodically until the devices we expect appear.
            bool claimed = false;
            for (int probe = 0; probe < 14; ++probe)
            {
                std::this_thread::sleep_for(std::chrono::milliseconds(1500));
                if (engine_ != nullptr)
                    engine_->notifyDeviceChange();
                if (openRgbDevicesClaimed())
                {
                    claimed = true;
                    break;
                }
            }

            if (claimed)
            {
                std::printf("[openrgb] service restarted; all present devices claimed\n");
                std::fflush(stdout);
                ok = true;
                break;
            }

            std::printf("[openrgb] a present device is still unclaimed after the "
                        "restart%s\n",
                        attempt < kMaxAttempts ? "; retrying"
                                               : "; giving up, restart the "
                                                 "OpenRGB service by hand");
            std::fflush(stdout);
        }

        restartInFlight_.store(false);

        // Worth interrupting for only when the user asked, or when it failed.
        // A silent failure is what let the 2026-08-03 outage run for 41
        // minutes; a balloon on every successful KVM switch would be its own
        // nuisance.
        if (hwnd_ != nullptr && (force || !ok))
            PostMessageW(static_cast<HWND>(hwnd_), WM_RESTART_DONE,
                         ok ? 1u : 0u, 0);
    }).detach();
}

void TrayApp::startEngineThread()
{
    running_.store(true);
    engineThread_ = std::thread([this] {
        std::size_t current = activeProfile_;
        while (running_.load())
        {
            const std::size_t wanted = pendingProfile_.load();
            if (wanted != current)
            {
                current = wanted;
                engine_->setEffect(profiles()[current].create());
            }
            engine_->tick();
        }
    });
}

void TrayApp::stopEngineThread()
{
    if (!running_.exchange(false))
        return;
    if (engineThread_.joinable())
        engineThread_.join();
}

void TrayApp::selectProfile(std::size_t index)
{
    if (index >= profiles().size() || index == activeProfile_)
        return;
    activeProfile_ = index;
    pendingProfile_.store(index);  // engine thread picks this up next tick
    updateIcon();

    saveState();
}

void TrayApp::togglePin(std::size_t index)
{
    if (index >= profiles().size())
        return;
    if (pins_.toggle(profiles()[index].id) == PinList::Toggle::Full)
    {
        showBalloon(L"Favourites are full (5). Unpin one first.", NIIF_INFO);
        return;
    }
    saveState();
}

void TrayApp::saveState() const
{
    // Remember the choice for next launch. A failure here is deliberately
    // ignored: not remembering a profile is not worth interrupting anyone over.
    // Profile and pins are always written together -- writing either alone
    // would silently erase the other.
    AppState state;
    state.profileId = profiles()[activeProfile_].id;
    state.pinned = pins_.ids();
    state.save();
}

void TrayApp::showBalloon(const wchar_t* text, unsigned long flags)
{
    if (!iconAdded_ || hwnd_ == nullptr)
        return;
    NOTIFYICONDATAW data = makeNotifyData(static_cast<HWND>(hwnd_));
    data.uFlags = NIF_INFO;
    wcscpy_s(data.szInfoTitle, L"occam");
    wcsncpy_s(data.szInfo, text, _TRUNCATE);
    data.dwInfoFlags = flags;
    Shell_NotifyIconW(NIM_MODIFY, &data);
}

void TrayApp::restartSelf()
{
    wchar_t exePath[MAX_PATH]{};
    if (GetModuleFileNameW(nullptr, exePath, MAX_PATH) == 0)
        return;

    // Hand the replacement our pid so it waits for us to exit before opening
    // any device. Without that the two briefly contend for the same HID handles
    // and the new one starts up with devices it cannot claim.
    //
    // The active profile is not passed along: it is already persisted, so the
    // replacement restores it the same way it would after a reboot. One code
    // path, not two.
    std::wstring command = L"\"" + std::wstring(exePath) + L"\" --restart-after "
                         + std::to_wstring(GetCurrentProcessId());

    // Release the single-instance mutex first, or the replacement refuses to
    // start on the grounds that we are still running.
    if (singleInstanceMutex_ != nullptr)
    {
        ReleaseMutex(singleInstanceMutex_);
        CloseHandle(singleInstanceMutex_);
        singleInstanceMutex_ = nullptr;
    }

    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION process{};

    if (CreateProcessW(nullptr, command.data(), nullptr, nullptr, FALSE,
                       CREATE_NO_WINDOW, nullptr, nullptr, &startup, &process))
    {
        CloseHandle(process.hThread);
        CloseHandle(process.hProcess);
        PostQuitMessage(0);
    }
    else
    {
        std::printf("[restart] could not relaunch (error %lu)\n", GetLastError());
        std::fflush(stdout);
    }
}

void TrayApp::appendProfileItem(void* menu, std::size_t index)
{
    if (index >= profiles().size())
        return;
    const std::wstring label = widen(profiles()[index].label);
    const bool active = index == activeProfile_;

    // The colour chip beside each name is the same swatch shown at the centre
    // of the tray icon, so the mapping can be learned by using it. Set in the
    // same call that inserts the item, by position: a pinned profile appears
    // twice with one command id, and a lookup by command reaches only the first.
    void* chip = (active && index < swatchesActive_.size())
                     ? swatchesActive_[index]
                     : (index < swatches_.size() ? swatches_[index] : nullptr);

    MENUITEMINFOW info{};
    info.cbSize = sizeof(info);
    info.fMask = MIIM_ID | MIIM_STRING | MIIM_STATE | (chip != nullptr ? MIIM_BITMAP : 0);
    info.wID = kMenuBase + static_cast<UINT>(index);
    info.dwTypeData = const_cast<wchar_t*>(label.c_str());
    info.fState = active ? MFS_CHECKED : MFS_UNCHECKED;
    info.hbmpItem = static_cast<HBITMAP>(chip);

    HMENU target = static_cast<HMENU>(menu);
    InsertMenuItemW(target, static_cast<UINT>(GetMenuItemCount(target)), TRUE, &info);
}

void TrayApp::showMenu()
{
    HMENU menu = CreatePopupMenu();
    if (menu == nullptr)
        return;

    // A non-interactive title, so the menu identifies itself. Disabled rather
    // than merely unclickable, which is what makes it read as a heading instead
    // of an option that does nothing.
    const char* activeLabel = profiles()[activeProfile_].label;
    std::wstring title = L"occam — ";
    title.append(activeLabel, activeLabel + std::strlen(activeLabel));
    AppendMenuW(menu, MF_STRING | MF_DISABLED | MF_GRAYED, 0, title.c_str());
    if (titleIcon_ != nullptr)
    {
        MENUITEMINFOW titleInfo{};
        titleInfo.cbSize = sizeof(titleInfo);
        titleInfo.fMask = MIIM_BITMAP;
        titleInfo.hbmpItem = static_cast<HBITMAP>(titleIcon_);
        SetMenuItemInfoW(menu, 0, TRUE, &titleInfo);
    }
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);

    const auto& list = profiles();

    // Favourites first, in the order they were pinned. A pinned profile also
    // stays in its category: a pin is a shortcut, not a move.
    for (const std::string& id : pins_.ids())
        appendProfileItem(menu, profileIndex(id.c_str()));
    if (!pins_.ids().empty())
        AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);

    // Uncategorised profiles -- Off and Focus -- sit at the top level, so the
    // "make it stop" option is never more than one click away.
    for (std::size_t i = 0; i < list.size(); ++i)
        if (list[i].category == Category::None)
            appendProfileItem(menu, i);
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);

    for (Category category : {Category::Tech, Category::Organic, Category::Seasonal})
    {
        HMENU sub = CreatePopupMenu();
        if (sub == nullptr)
            continue;
        for (std::size_t i = 0; i < list.size(); ++i)
            if (list[i].category == category)
                appendProfileItem(sub, i);

        // Category items carry no chip, so MF_CHECKED is visible on them: it
        // marks where the active profile lives. The submenu is owned by the
        // parent and destroyed with it.
        const bool holdsActive = list[activeProfile_].category == category;
        AppendMenuW(menu, MF_POPUP | (holdsActive ? MF_CHECKED : 0),
                    reinterpret_cast<UINT_PTR>(sub),
                    widen(categoryLabel(category)).c_str());
    }
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);

    // The visible half of pinning; right-clicking any profile is the shortcut.
    {
        const std::wstring label = widen(list[activeProfile_].label);
        const bool pinned = pins_.contains(list[activeProfile_].id);
        const bool refused = !pinned && pins_.full();
        const std::wstring text = pinned    ? L"Unpin \"" + label + L"\""
                                : refused   ? L"Pin \"" + label + L"\" (5 max)"
                                            : L"Pin \"" + label + L"\"";
        AppendMenuW(menu, MF_STRING | (refused ? (MF_DISABLED | MF_GRAYED) : 0),
                    kMenuPinToggle, text.c_str());
    }
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING | (preview_.visible() ? MF_CHECKED : 0),
                kMenuPreview, L"Preview window");

    // The manual counterpart to the automatic recovery. That recovery can still
    // lose its race on a slow enumeration, and when it does the only remedy is
    // restarting the service -- which otherwise means an elevated prompt and
    // knowing that is the remedy at all.
    //
    // Greyed rather than hidden when we cannot control the service: the item
    // being visible but unavailable says the capability exists and this process
    // lacks the privilege, where hiding it would just look like it is missing.
    AppendMenuW(menu,
                MF_STRING | (serviceControllable_ ? 0 : (MF_DISABLED | MF_GRAYED)),
                kMenuRestartOpenRgb,
                serviceControllable_ ? L"Restart OpenRGB service"
                                     : L"Restart OpenRGB service (needs elevation)");

    // Named rather than just "Restart" now that two different things can be
    // restarted from this menu.
    AppendMenuW(menu, MF_STRING, kMenuRestart, L"Restart occam");
    AppendMenuW(menu, MF_STRING, kMenuExit, L"Exit");

    POINT cursor{};
    GetCursorPos(&cursor);

    // Required so the menu dismisses when the user clicks elsewhere; without it
    // the popup can be left orphaned on screen.
    SetForegroundWindow(static_cast<HWND>(hwnd_));
    // No TPM_RIGHTBUTTON: right-click on a profile toggles its pin (via
    // WM_MENURBUTTONUP) instead of selecting it. Left-click selects.
    TrackPopupMenu(menu, 0, cursor.x, cursor.y, 0,
                   static_cast<HWND>(hwnd_), nullptr);
    PostMessageW(static_cast<HWND>(hwnd_), WM_NULL, 0, 0);
    DestroyMenu(menu);
}

long long TrayApp::handleMessage(unsigned msg, unsigned long long wparam,
                                 long long lparam)
{
    // Registered messages have no compile-time value, so they cannot be a
    // switch case.
    if (msg == taskbarCreated_ && taskbarCreated_ != 0)
    {
        iconAdded_ = false;
        addIcon();
        return 0;
    }

    switch (msg)
    {
    case WM_RESTART_DONE:
    {
        const bool ok = wparam != 0;
        showBalloon(ok ? L"OpenRGB restarted. Every connected device was claimed."
                       : L"OpenRGB restarted, but a connected device was not "
                         L"claimed. Try again, or restart the service by hand.",
                    ok ? NIIF_INFO : NIIF_WARNING);
        return 0;
    }

    case WM_TRAY:
        if (LOWORD(lparam) == WM_RBUTTONUP || LOWORD(lparam) == WM_CONTEXTMENU
            || LOWORD(lparam) == WM_LBUTTONUP)
        {
            showMenu();
        }
        return 0;

    case WM_COMMAND:
    {
        const UINT id = LOWORD(wparam);
        if (id == kMenuExit)
        {
            PostQuitMessage(0);
        }
        else if (id == kMenuRestart)
        {
            restartSelf();
        }
        else if (id == kMenuPreview)
        {
            preview_.toggle();
        }
        else if (id == kMenuRestartOpenRgb)
        {
            // Forced: the throttle exists to stop a bouncing device causing a
            // restart loop, and someone choosing this from the menu is neither
            // a bounce nor a loop. Declining their request because an automatic
            // restart happened recently would look simply broken.
            restartOpenRgbAsync("requested from the tray", true);
        }
        else if (id == kMenuPinToggle)
        {
            togglePin(activeProfile_);
        }
        else if (id >= kMenuBase && id < kMenuBase + profiles().size())
        {
            selectProfile(id - kMenuBase);
        }
        return 0;
    }

    case WM_MENURBUTTONUP:
    {
        // Right-click on a profile toggles its pin without selecting it. The
        // menu is then closed: it was built before the change, and a stale
        // menu showing the old pins would look like the click did nothing.
        const UINT id = GetMenuItemID(reinterpret_cast<HMENU>(lparam),
                                      static_cast<int>(wparam));
        if (id != static_cast<UINT>(-1) && id >= kMenuBase
            && id < kMenuBase + profiles().size())
        {
            togglePin(id - kMenuBase);
            EndMenu();
        }
        return 0;
    }

    case WM_POWERBROADCAST:
        // Waking up. Treated as more severe than a hotplug, since everything
        // was torn down while we slept.
        if (wparam == PBT_APMRESUMEAUTOMATIC || wparam == PBT_APMRESUMESUSPEND)
            onResume();
        return TRUE;

    case WM_DEVICECHANGE:
        // Arrival or removal of anything. We deliberately do not filter on a
        // specific device: the engine re-checks everything cheaply, and the
        // alternative is registering interface notifications for devices that
        // may not exist yet -- which is precisely the case that matters, since
        // the soundbar leaves the bus entirely when idle.
        onDeviceChange();
        return TRUE;

    case WM_INPUT:
    {
        // Must not block: this runs on the UI thread in the input path's wake.
        // Resolve nothing here, just hand the engine a key code and return.
        RAWINPUT raw{};
        UINT size = sizeof(raw);
        if (GetRawInputData(reinterpret_cast<HRAWINPUT>(lparam), RID_INPUT,
                            &raw, &size, sizeof(RAWINPUTHEADER))
            != static_cast<UINT>(-1)
            && raw.header.dwType == RIM_TYPEKEYBOARD)
        {
            // Key-up is read only to clear the held-key flag below; nothing
            // downstream ever hears about it. The virtual-key code becomes a
            // canvas coordinate immediately and is never recorded, mapped to a
            // character, or retained -- we want "a key here, now", nothing more.
            // Raw Input reports the *generic* VK_SHIFT / VK_CONTROL / VK_MENU
            // rather than the left/right variants, so a bare lookup misses
            // every modifier. Resolve the side from the scan code and the E0
            // extended flag, which is the only way to tell them apart here.
            USHORT vkey = raw.data.keyboard.VKey;
            const bool extended = (raw.data.keyboard.Flags & RI_KEY_E0) != 0;
            switch (vkey)
            {
            case VK_SHIFT:
                vkey = static_cast<USHORT>(MapVirtualKeyW(
                    raw.data.keyboard.MakeCode, MAPVK_VSC_TO_VK_EX));
                break;
            case VK_CONTROL:
                vkey = extended ? VK_RCONTROL : VK_LCONTROL;
                break;
            case VK_MENU:
                vkey = extended ? VK_RMENU : VK_LMENU;
                break;
            default:
                break;
            }

            // Forward the transition and decide nothing: what counts as a
            // keypress -- notably whether an auto-repeat does -- belongs to the
            // engine, so that every input source shares one answer rather than
            // each remembering to implement the same rule.
            const bool isBreak = (raw.data.keyboard.Flags & RI_KEY_BREAK) != 0;
            const bool becameKeypress =
                engine_ != nullptr && engine_->postKey(vkey, !isBreak);

            if (becameKeypress && traceInput_)
            {
                // A count, never identity. This answers "are keypresses
                // reaching the engine at all" without recording what was typed.
                // Counted on what the engine accepted, so it does not inflate
                // with repeats.
                std::printf("[input] keypress reached the engine (%llu total)\n",
                            static_cast<unsigned long long>(++keysSeen_));
                std::fflush(stdout);
            }
        }
        // WM_INPUT must reach DefWindowProc so the system can clean up the
        // buffered input, even though we have already consumed it.
        break;
    }

    case WM_CLOSE:
        PostQuitMessage(0);
        return 0;

    default:
        break;
    }
    return DefWindowProcW(static_cast<HWND>(hwnd_), msg, wparam, lparam);
}

long long __stdcall TrayApp::windowProc(void* hwnd, unsigned msg,
                                        unsigned long long wparam, long long lparam)
{
    auto* self = reinterpret_cast<TrayApp*>(
        GetWindowLongPtrW(static_cast<HWND>(hwnd), GWLP_USERDATA));

    if (msg == WM_NCCREATE)
    {
        auto* create = reinterpret_cast<CREATESTRUCTW*>(lparam);
        self = static_cast<TrayApp*>(create->lpCreateParams);
        self->hwnd_ = hwnd;
        SetWindowLongPtrW(static_cast<HWND>(hwnd), GWLP_USERDATA,
                          reinterpret_cast<LONG_PTR>(self));
    }

    if (self != nullptr)
        return self->handleMessage(msg, wparam, lparam);
    return DefWindowProcW(static_cast<HWND>(hwnd), msg, wparam, lparam);
}

int TrayApp::run()
{
    MSG message{};
    while (GetMessageW(&message, nullptr, 0, 0) > 0)
    {
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
    stopEngineThread();
    return static_cast<int>(message.wParam);
}

}  // namespace occam
