#include "tray.hpp"

#include <windows.h>

#include <shellapi.h>

#include <cmath>
#include <vector>

namespace occam {
namespace {

constexpr wchar_t kWindowClass[] = L"OccamTrayWindow";
constexpr wchar_t kMutexName[] = L"Local\\OccamSingleInstance";
constexpr UINT WM_TRAY = WM_APP + 1;
constexpr UINT kMenuBase = 1000;
constexpr UINT kMenuExit = 900;

/// Build the aperture-ring icon at runtime, tinted by the active profile.
///
/// Generated rather than loaded so the colour can follow the profile: a glance
/// at the tray then says which one is live without opening the menu. Same
/// geometry as tools/make_icon.py -- a ring with a gap at the lower left.
HICON buildIcon(Rgb accent, int size)
{
    const int super = 4;  // supersample factor, for smooth edges
    const int hi = size * super;
    const double centre = (hi - 1) / 2.0;
    const double outer = hi * 0.46;
    const double inner = hi * 0.27;
    const double gapCentre = 215.0 * 3.14159265358979 / 180.0;
    const double gapHalf = 34.0 * 3.14159265358979 / 180.0;

    std::vector<double> coverage(static_cast<std::size_t>(size) * size, 0.0);
    std::vector<double> glowSum(static_cast<std::size_t>(size) * size, 0.0);

    for (int sy = 0; sy < hi; ++sy)
    {
        const double dy = sy - centre;
        for (int sx = 0; sx < hi; ++sx)
        {
            const double dx = sx - centre;
            const double radius = std::sqrt(dx * dx + dy * dy);
            if (radius < inner || radius > outer)
                continue;

            double angle = std::atan2(dy, dx);
            if (angle < 0.0)
                angle += 2.0 * 3.14159265358979;
            double delta = std::fabs(std::fmod(angle - gapCentre + 3.0 * 3.14159265358979,
                                               2.0 * 3.14159265358979)
                                     - 3.14159265358979);
            if (delta < gapHalf)
                continue;

            const double mid = (inner + outer) * 0.5;
            const double edge = 1.0 - std::fabs(radius - mid) / ((outer - inner) * 0.5);
            const std::size_t index =
                static_cast<std::size_t>(sy / super) * size + (sx / super);
            coverage[index] += 1.0;
            glowSum[index] += 0.55 + 0.45 * (edge > 0.0 ? edge : 0.0);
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
        const double glow = glowSum[i] / coverage[i];

        // Premultiply: layered tray rendering expects it, and skipping it makes
        // antialiased edges fringe against dark taskbars.
        const auto channel = [&](std::uint8_t c) {
            const double v = c / 255.0 * glow * alpha;
            return static_cast<std::uint32_t>(v * 255.0 + 0.5);
        };
        pixels[i] = (static_cast<std::uint32_t>(alpha * 255.0 + 0.5) << 24)
                  | (channel(accent.r) << 16)
                  | (channel(accent.g) << 8)
                  | channel(accent.b);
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
    stopEngineThread();

    if (iconAdded_ && hwnd_ != nullptr)
    {
        NOTIFYICONDATAW data = makeNotifyData(static_cast<HWND>(hwnd_));
        Shell_NotifyIconW(NIM_DELETE, &data);
    }
    if (icon_ != nullptr)
        DestroyIcon(static_cast<HICON>(icon_));
    if (hwnd_ != nullptr)
        DestroyWindow(static_cast<HWND>(hwnd_));
    if (singleInstanceMutex_ != nullptr)
        CloseHandle(singleInstanceMutex_);
}

bool TrayApp::initialise(Engine& engine, const std::string& startProfile)
{
    engine_ = &engine;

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

    activeProfile_ = profileIndex(startProfile.c_str());
    pendingProfile_.store(activeProfile_);
    engine_->setEffect(profiles()[activeProfile_].create());

    updateIcon();

    NOTIFYICONDATAW data = makeNotifyData(static_cast<HWND>(hwnd_));
    data.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    data.uCallbackMessage = WM_TRAY;
    data.hIcon = static_cast<HICON>(icon_);
    wcscpy_s(data.szTip, L"occam");
    iconAdded_ = Shell_NotifyIconW(NIM_ADD, &data) != FALSE;

    startEngineThread();
    return true;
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
}

void TrayApp::showMenu()
{
    HMENU menu = CreatePopupMenu();
    if (menu == nullptr)
        return;

    const auto& list = profiles();
    for (std::size_t i = 0; i < list.size(); ++i)
    {
        std::wstring label(list[i].label, list[i].label + std::strlen(list[i].label));
        AppendMenuW(menu, MF_STRING | (i == activeProfile_ ? MF_CHECKED : 0),
                    kMenuBase + i, label.c_str());
    }
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, kMenuExit, L"Exit");

    POINT cursor{};
    GetCursorPos(&cursor);

    // Required so the menu dismisses when the user clicks elsewhere; without it
    // the popup can be left orphaned on screen.
    SetForegroundWindow(static_cast<HWND>(hwnd_));
    TrackPopupMenu(menu, TPM_RIGHTBUTTON, cursor.x, cursor.y, 0,
                   static_cast<HWND>(hwnd_), nullptr);
    PostMessageW(static_cast<HWND>(hwnd_), WM_NULL, 0, 0);
    DestroyMenu(menu);
}

long long TrayApp::handleMessage(unsigned msg, unsigned long long wparam,
                                 long long lparam)
{
    switch (msg)
    {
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
        else if (id >= kMenuBase && id < kMenuBase + profiles().size())
        {
            selectProfile(id - kMenuBase);
        }
        return 0;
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
