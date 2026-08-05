#pragma once

#include "core/engine.hpp"

namespace occam {

/// A live view of the shared canvas and what each device makes of it.
///
/// Exists to be watched rather than to diagnose: three devices sampling one
/// field is the whole idea of this project, and it is otherwise invisible.
///
/// The panes are stacked at a common width so that columns line up between
/// them. That alignment is the point -- a firework bursting at one canvas
/// column should visibly land on particular keys and bloom at the same place
/// on the soundbar, and stacking them any other way loses the correspondence
/// that the whole sampling model is built on.
class PreviewWindow
{
public:
    ~PreviewWindow();

    PreviewWindow(const PreviewWindow&) = delete;
    PreviewWindow& operator=(const PreviewWindow&) = delete;
    PreviewWindow() = default;

    /// Bind to the engine whose state is shown. Does not create the window.
    void attach(Engine& engine) { engine_ = &engine; }

    bool visible() const { return visible_; }

    /// Show if hidden, hide if shown. Creates the window on first use, so an
    /// unopened preview costs nothing but a null pointer.
    void toggle();
    void hide();

    /// Tear the window down. Safe to call whether or not it was ever created.
    void destroy();

private:
    static long long __stdcall windowProc(void* hwnd, unsigned msg,
                                          unsigned long long wparam,
                                          long long lparam);
    long long handleMessage(unsigned msg, unsigned long long wparam,
                            long long lparam);

    bool create();
    void paint();
    void showContextMenu();
    void applyTopmost();

    /// Client height needed for the current content, so the window can be
    /// sized to its panes rather than the panes to the window.
    int desiredClientHeight(int clientWidth) const;

    void* hwnd_ = nullptr;
    void* font_ = nullptr;
    void* fontSmall_ = nullptr;
    Engine* engine_ = nullptr;

    bool visible_ = false;

    /// Kept above other windows by default: this is a thing you glance at while
    /// doing something else, which is exactly what it cannot do behind them.
    bool topmost_ = true;

    /// Screen and LED are not remotely the same display. A keyboard at 0.06 is
    /// clearly lit in a dim room, while the same value on a monitor is nearly
    /// black -- so the dim profiles would look broken here without a boost.
    /// The ASCII preview already doubles brightness for this reason.
    bool boost_ = true;

    EngineSnapshot snapshot_;
    unsigned dpi_ = 96;

    /// Shown only once a snapshot has sized it. The window is created before
    /// the engine has published anything, so revealing it immediately means a
    /// visible jump from a stub to its real size a frame later.
    bool pendingShow_ = false;
    int showAttempts_ = 0;

    /// Frames seen and when, so the header can show the rate actually achieved
    /// rather than the rate the engine is aiming for.
    unsigned long long lastTicks_ = 0;
    float measuredHz_ = 0.0f;
    long long lastRateSample_ = 0;
};

}  // namespace occam
