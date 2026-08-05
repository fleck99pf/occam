#include "preview_window.hpp"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <functional>
#include <string>
#include <vector>

namespace occam {
namespace {

constexpr wchar_t kWindowClass[] = L"OccamPreviewWindow";
constexpr UINT kTimerId = 1;

/// ~15Hz. A person watching a window cannot see more, and the engine is
/// publishing at 25Hz, so anything faster only burns CPU on a toy.
constexpr UINT kRepaintMs = 66;

constexpr UINT kMenuTopmost = 1;
constexpr UINT kMenuBoost = 2;
constexpr UINT kMenuClose = 3;

/// Reference metrics at 96 DPI, scaled up from there.
constexpr int kBaseWidth = 520;
constexpr int kBaseMargin = 12;
constexpr int kBaseHeader = 22;
constexpr int kBaseLabel = 15;
constexpr int kBaseGap = 9;

COLORREF background() { return RGB(16, 16, 19); }

std::wstring widen(const std::string& text)
{
    if (text.empty())
        return {};
    const int size = MultiByteToWideChar(CP_UTF8, 0, text.c_str(),
                                         static_cast<int>(text.size()),
                                         nullptr, 0);
    std::wstring out(static_cast<std::size_t>(size), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()),
                        out.data(), size);
    return out;
}

const char* samplingName(Sampling sampling)
{
    switch (sampling)
    {
    case Sampling::Point:          return "point";
    case Sampling::HorizontalWash: return "wash";
    case Sampling::Ambient:        return "ambient";
    }
    return "?";
}

}  // namespace

PreviewWindow::~PreviewWindow()
{
    destroy();
}

void PreviewWindow::toggle()
{
    if (visible_)
    {
        hide();
        return;
    }

    if (hwnd_ == nullptr && !create())
        return;

    visible_ = true;
    if (engine_ != nullptr)
        engine_->setSnapshotEnabled(true);

    pendingShow_ = true;
    showAttempts_ = 0;
    SetTimer(static_cast<HWND>(hwnd_), kTimerId, kRepaintMs, nullptr);
}

void PreviewWindow::hide()
{
    if (hwnd_ == nullptr)
        return;

    KillTimer(static_cast<HWND>(hwnd_), kTimerId);
    ShowWindow(static_cast<HWND>(hwnd_), SW_HIDE);
    visible_ = false;
    pendingShow_ = false;

    // Stop the engine copying state nobody is looking at. This is the whole
    // reason the snapshot is opt-in rather than always published.
    if (engine_ != nullptr)
        engine_->setSnapshotEnabled(false);
}

void PreviewWindow::destroy()
{
    if (hwnd_ != nullptr)
    {
        KillTimer(static_cast<HWND>(hwnd_), kTimerId);
        DestroyWindow(static_cast<HWND>(hwnd_));
        hwnd_ = nullptr;
    }
    if (font_ != nullptr)
    {
        DeleteObject(static_cast<HFONT>(font_));
        font_ = nullptr;
    }
    if (fontSmall_ != nullptr)
    {
        DeleteObject(static_cast<HFONT>(fontSmall_));
        fontSmall_ = nullptr;
    }
    visible_ = false;
    if (engine_ != nullptr)
        engine_->setSnapshotEnabled(false);
}

long long __stdcall PreviewWindow::windowProc(void* hwnd, unsigned msg,
                                              unsigned long long wparam,
                                              long long lparam)
{
    auto* self = reinterpret_cast<PreviewWindow*>(
        GetWindowLongPtrW(static_cast<HWND>(hwnd), GWLP_USERDATA));

    if (msg == WM_NCCREATE)
    {
        auto* create = reinterpret_cast<CREATESTRUCTW*>(lparam);
        SetWindowLongPtrW(static_cast<HWND>(hwnd), GWLP_USERDATA,
                          reinterpret_cast<LONG_PTR>(create->lpCreateParams));
    }

    if (self != nullptr)
    {
        const long long handled = self->handleMessage(msg, wparam, lparam);
        if (handled != -1)
            return handled;
    }
    return DefWindowProcW(static_cast<HWND>(hwnd), msg, wparam, lparam);
}

bool PreviewWindow::create()
{
    HINSTANCE instance = GetModuleHandleW(nullptr);

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = reinterpret_cast<WNDPROC>(&PreviewWindow::windowProc);
    wc.hInstance = instance;
    wc.lpszClassName = kWindowClass;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = nullptr;   // painted entirely by us; no flicker
    RegisterClassExW(&wc);

    // No maximise box: the panes scale to an integer cell size, so an
    // arbitrary huge window would just letterbox.
    const DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX
                      | WS_SIZEBOX;

    HWND hwnd = CreateWindowExW(WS_EX_TOOLWINDOW, kWindowClass, L"occam preview",
                                style, CW_USEDEFAULT, CW_USEDEFAULT, 100, 100,
                                nullptr, nullptr, instance, this);
    if (hwnd == nullptr)
        return false;
    hwnd_ = hwnd;

    dpi_ = static_cast<unsigned>(GetDpiForWindow(hwnd));
    if (dpi_ == 0)
        dpi_ = 96;

    const auto scaled = [this](int base) {
        return MulDiv(base, static_cast<int>(dpi_), 96);
    };

    const auto makeFont = [&](int height, int weight) {
        return CreateFontW(-scaled(height), 0, 0, 0, weight, FALSE, FALSE, FALSE,
                           DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                           CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                           DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
    };
    font_ = makeFont(12, FW_SEMIBOLD);
    fontSmall_ = makeFont(10, FW_NORMAL);

    // Size the window to its content rather than the reverse, so cells come
    // out as whole pixels and every column is the same width.
    const int clientWidth = scaled(kBaseWidth);
    RECT rect{0, 0, clientWidth, desiredClientHeight(clientWidth)};
    AdjustWindowRectEx(&rect, style, FALSE, WS_EX_TOOLWINDOW);
    SetWindowPos(hwnd, nullptr, 0, 0, rect.right - rect.left,
                 rect.bottom - rect.top, SWP_NOMOVE | SWP_NOZORDER);
    return true;
}

int PreviewWindow::desiredClientHeight(int clientWidth) const
{
    const auto scaled = [this](int base) {
        return MulDiv(base, static_cast<int>(dpi_), 96);
    };

    const int margin = scaled(kBaseMargin);
    const int content = clientWidth - margin * 2;
    int height = margin + scaled(kBaseHeader);

    // The canvas, then one pane per device.
    const auto addPane = [&](std::size_t cols, std::size_t rows) {
        if (cols == 0)
            return;
        const int cell = std::max(1, content / static_cast<int>(cols));
        height += scaled(kBaseLabel) + cell * static_cast<int>(rows)
                + scaled(kBaseGap);
    };

    addPane(snapshot_.canvas.width(), snapshot_.canvas.height());
    for (const DeviceSnapshot& device : snapshot_.devices)
    {
        const std::size_t cols = device.width > 0 ? device.width
                                                  : device.leds.size();
        const std::size_t rows = device.height > 0 ? device.height : 1;
        addPane(cols, rows);
    }

    return height + margin;
}

void PreviewWindow::applyTopmost()
{
    if (hwnd_ == nullptr)
        return;
    SetWindowPos(static_cast<HWND>(hwnd_),
                 topmost_ ? HWND_TOPMOST : HWND_NOTOPMOST, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
}

void PreviewWindow::showContextMenu()
{
    HMENU menu = CreatePopupMenu();
    if (menu == nullptr)
        return;

    AppendMenuW(menu, MF_STRING | (topmost_ ? MF_CHECKED : 0), kMenuTopmost,
                L"Always on top");
    AppendMenuW(menu, MF_STRING | (boost_ ? MF_CHECKED : 0), kMenuBoost,
                L"Boost dim values (gamma)");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, kMenuClose, L"Close");

    POINT cursor{};
    GetCursorPos(&cursor);
    SetForegroundWindow(static_cast<HWND>(hwnd_));
    const int choice = static_cast<int>(TrackPopupMenu(
        menu, TPM_RIGHTBUTTON | TPM_RETURNCMD, cursor.x, cursor.y, 0,
        static_cast<HWND>(hwnd_), nullptr));
    DestroyMenu(menu);

    switch (choice)
    {
    case kMenuTopmost:
        topmost_ = !topmost_;
        applyTopmost();
        break;
    case kMenuBoost:
        boost_ = !boost_;
        break;
    case kMenuClose:
        hide();
        break;
    default:
        break;
    }
}

void PreviewWindow::paint()
{
    HWND hwnd = static_cast<HWND>(hwnd_);

    RECT client{};
    GetClientRect(hwnd, &client);
    const int width = client.right;
    const int height = client.bottom;
    if (width <= 0 || height <= 0)
        return;

    PAINTSTRUCT ps{};
    HDC screen = BeginPaint(hwnd, &ps);

    // Draw into a bitmap and blit once: at this repaint rate, painting cell by
    // cell straight to the window flickers badly.
    HDC dc = CreateCompatibleDC(screen);
    HBITMAP buffer = CreateCompatibleBitmap(screen, width, height);
    HGDIOBJ oldBitmap = SelectObject(dc, buffer);

    RECT all{0, 0, width, height};
    HBRUSH back = CreateSolidBrush(background());
    FillRect(dc, &all, back);
    DeleteObject(back);

    SetBkMode(dc, TRANSPARENT);

    // The stock DC brush avoids creating and destroying a brush per cell --
    // there are several hundred of them every frame.
    SelectObject(dc, GetStockObject(DC_BRUSH));

    const auto scaled = [this](int base) {
        return MulDiv(base, static_cast<int>(dpi_), 96);
    };
    const int margin = scaled(kBaseMargin);
    const int content = width - margin * 2;
    int y = margin;

    // A curve, not a multiplier. Doubling lifts the dim profiles but clips the
    // bright ones: Plasma sits near 0.5, so a 2x gain drives most of it to
    // white and flattens precisely the contrast a keypress adds on top -- the
    // reaction was still there, the preview just could not show it. Gamma
    // brightens the low end harder and never clips, so ordering and contrast
    // survive across the whole range.
    const auto shape = [this](float v) {
        v = std::clamp(v, 0.0f, 1.0f);
        return boost_ ? std::pow(v, 1.0f / 2.2f) : v;
    };
    const auto toColour = [&shape](const Texel& texel) {
        const auto channel = [&shape](float v) {
            return static_cast<int>(shape(v) * 255.0f + 0.5f);
        };
        return RGB(channel(texel.r), channel(texel.g), channel(texel.b));
    };

    // Header.
    SelectObject(dc, static_cast<HFONT>(font_));
    SetTextColor(dc, RGB(226, 226, 236));
    {
        char line[192];
        std::snprintf(line, sizeof(line),
                      "%s   %.0f Hz   target %d Hz%s%s",
                      snapshot_.effectName.c_str(), measuredHz_,
                      snapshot_.tickHz,
                      snapshot_.reactiveActive ? "   reacting" : "",
                      boost_ ? "   gamma" : "   linear");
        const std::wstring text = widen(line);
        TextOutW(dc, margin, y, text.c_str(), static_cast<int>(text.size()));
    }
    y += scaled(kBaseHeader);

    // One pane: a grid of cells, each inset by a pixel. The inset is what
    // shows the cell structure -- an actual gridline would be brighter than
    // most of the content, which is frequently near black.
    const auto drawPane = [&](const std::string& label, std::size_t cols,
                              std::size_t rows,
                              const std::function<COLORREF(std::size_t,
                                                           std::size_t)>& at) {
        if (cols == 0 || rows == 0)
            return;

        SelectObject(dc, static_cast<HFONT>(fontSmall_));
        SetTextColor(dc, RGB(138, 138, 152));
        const std::wstring text = widen(label);
        TextOutW(dc, margin, y, text.c_str(), static_cast<int>(text.size()));
        y += scaled(kBaseLabel);

        const int cell = std::max(1, content / static_cast<int>(cols));
        const int paneWidth = cell * static_cast<int>(cols);
        const int left = margin + (content - paneWidth) / 2;

        for (std::size_t row = 0; row < rows; ++row)
        {
            for (std::size_t col = 0; col < cols; ++col)
            {
                RECT r{left + static_cast<int>(col) * cell,
                       y + static_cast<int>(row) * cell,
                       left + static_cast<int>(col + 1) * cell - 1,
                       y + static_cast<int>(row + 1) * cell - 1};
                SetDCBrushColor(dc, at(col, row));
                FillRect(dc, &r, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
            }
        }
        y += cell * static_cast<int>(rows) + scaled(kBaseGap);
    };

    char label[160];
    std::snprintf(label, sizeof(label), "canvas  %zux%zu",
                  snapshot_.canvas.width(), snapshot_.canvas.height());
    drawPane(label, snapshot_.canvas.width(), snapshot_.canvas.height(),
             [&](std::size_t col, std::size_t row) {
                 return toColour(snapshot_.canvas.at(col, row));
             });

    for (const DeviceSnapshot& device : snapshot_.devices)
    {
        const std::size_t cols = device.width > 0 ? device.width
                                                  : device.leds.size();
        const std::size_t rows = device.height > 0 ? device.height : 1;
        if (cols == 0)
            continue;

        std::snprintf(label, sizeof(label), "%s  %zu LEDs, %s%s",
                      device.name.c_str(), device.leds.size(),
                      samplingName(device.sampling),
                      device.available ? "" : "  -- absent");

        drawPane(label, cols, rows, [&](std::size_t col, std::size_t row) {
            const std::size_t index = row * cols + col;
            if (index >= device.leds.size())
                return RGB(30, 30, 34);
            const Rgb led = device.leds[index];

            // Already 8-bit and already what went to the hardware, so it takes
            // the same curve by way of a round trip through 0..1.
            const auto channel = [&](std::uint8_t v) {
                return static_cast<int>(
                    shape(static_cast<float>(v) / 255.0f) * 255.0f + 0.5f);
            };
            return RGB(channel(led.r), channel(led.g), channel(led.b));
        });
    }

    BitBlt(screen, 0, 0, width, height, dc, 0, 0, SRCCOPY);

    SelectObject(dc, oldBitmap);
    DeleteObject(buffer);
    DeleteDC(dc);
    EndPaint(hwnd, &ps);
}

long long PreviewWindow::handleMessage(unsigned msg, unsigned long long wparam,
                                       long long lparam)
{
    switch (msg)
    {
    case WM_TIMER:
        if (wparam == kTimerId && engine_ != nullptr)
        {
            const bool got = engine_->copySnapshot(snapshot_);

            // Reveal once there is something to size against, or give up
            // waiting after a few frames so a stalled engine cannot leave the
            // window permanently invisible after the user asked for it.
            if (pendingShow_ && (got || ++showAttempts_ > 5))
            {
                pendingShow_ = false;
                ShowWindow(static_cast<HWND>(hwnd_), SW_SHOWNOACTIVATE);
                applyTopmost();
            }

            if (got)
            {
                // Derive the achieved rate here: FrameTimer knows only what it
                // is aiming for, and the interesting number is what it got.
                const long long nowMs = static_cast<long long>(GetTickCount64());
                if (lastRateSample_ != 0 && nowMs > lastRateSample_)
                {
                    const unsigned long long delta =
                        snapshot_.stats.ticks - lastTicks_;
                    const float seconds =
                        static_cast<float>(nowMs - lastRateSample_) / 1000.0f;
                    if (seconds > 0.0f)
                        measuredHz_ = static_cast<float>(delta) / seconds;
                }
                lastRateSample_ = nowMs;
                lastTicks_ = snapshot_.stats.ticks;

                // Height is a function of width here, since the cell size comes
                // from the width and every pane is that many cells tall. So the
                // window fits itself to its content -- which also absorbs a
                // device arriving or leaving, and corrects the first frame,
                // when nothing had been published yet to size against.
                RECT client{};
                GetClientRect(static_cast<HWND>(hwnd_), &client);
                const int want = desiredClientHeight(client.right);
                if (client.right > 0 && want != client.bottom)
                {
                    RECT rect{0, 0, client.right, want};
                    AdjustWindowRectEx(&rect, static_cast<DWORD>(GetWindowLongPtrW(
                                           static_cast<HWND>(hwnd_), GWL_STYLE)),
                                       FALSE, WS_EX_TOOLWINDOW);
                    SetWindowPos(static_cast<HWND>(hwnd_), nullptr, 0, 0,
                                 rect.right - rect.left, rect.bottom - rect.top,
                                 SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
                }

                InvalidateRect(static_cast<HWND>(hwnd_), nullptr, FALSE);
            }
        }
        return 0;

    case WM_PAINT:
        paint();
        return 0;

    case WM_ERASEBKGND:
        return 1;   // fully repainted every frame; erasing only flickers

    case WM_RBUTTONUP:
        showContextMenu();
        return 0;

    case WM_SIZE:
        InvalidateRect(static_cast<HWND>(hwnd_), nullptr, FALSE);
        return 0;

    case WM_GETMINMAXINFO:
    {
        // Below this the cells collapse to a pixel and it stops being a view
        // of anything.
        auto* info = reinterpret_cast<MINMAXINFO*>(lparam);
        info->ptMinTrackSize.x = MulDiv(320, static_cast<int>(dpi_), 96);
        info->ptMinTrackSize.y = MulDiv(240, static_cast<int>(dpi_), 96);
        return 0;
    }

    case WM_DPICHANGED:
    {
        dpi_ = HIWORD(wparam);
        const RECT* suggested = reinterpret_cast<const RECT*>(lparam);
        SetWindowPos(static_cast<HWND>(hwnd_), nullptr, suggested->left,
                     suggested->top, suggested->right - suggested->left,
                     suggested->bottom - suggested->top,
                     SWP_NOZORDER | SWP_NOACTIVATE);
        return 0;
    }

    case WM_CLOSE:
        // Hidden, never destroyed: the window keeps its size, position and
        // pin state so reopening it puts it back where it was.
        hide();
        return 0;

    default:
        break;
    }
    return -1;
}

}  // namespace occam
