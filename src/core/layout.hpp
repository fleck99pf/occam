#pragma once

#include "core/device.hpp"

namespace occam::layout {

/// Where each device sits on the shared canvas.
///
/// One place, because these numbers were previously duplicated: `attachDevices`
/// placed the keyboard at y=0.35 and Pong independently hardcoded the same 0.35
/// as its playfield top. Moving the desk meant editing two files with no
/// compiler error if you missed one.
///
/// Describes the physical arrangement: the soundbar sits behind and above the
/// keyboard, and the mouse to the lower right. See CLAUDE.md, Phase 2 design.

/// Canvas y where the keyboard's band begins. The soundbar's band is above it.
inline constexpr float kKeyboardTop = 0.35f;

/// The keyboard: the only crisp display, sampled per key.
inline constexpr CanvasRegion kKeyboard{0.0f, kKeyboardTop, 1.0f, 1.0f, 0.0f};

/// The soundbar: a diffuse reflector above the keyboard. `washHeight` reaches
/// past its own band on purpose -- its glow is not confined to the strip of
/// canvas directly behind it.
inline constexpr CanvasRegion kSoundbar{0.0f, 0.0f, 1.0f, 0.25f, 0.55f};

/// The mouse: no meaningful geometry, so this only says roughly where it sits
/// for the purpose of taking an overall tint.
inline constexpr CanvasRegion kMouse{0.55f, 0.55f, 1.0f, 1.0f, 0.0f};

}  // namespace occam::layout
