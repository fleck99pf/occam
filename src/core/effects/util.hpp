#pragma once

#include <cstdint>

#include "core/canvas.hpp"

/// Helpers shared by more than one effect.
///
/// These were previously copied between effect files -- `nextRandom` and
/// `randomUnit` existed in two translation units at once, so a change to either
/// silently applied to half the effects.
namespace occam::fx {

/// Deterministic 2D noise, 0..1.
///
/// Repeatable on purpose: a static pattern like the circuit traces must look
/// identical every run rather than reshuffling between launches.
float hashNoise(int x, int y, int seed = 0);

/// Linear congruential step. Enough randomness for sparkle, spawn timing and
/// flame flicker, and cheap enough for the animation hot path.
inline unsigned nextRandom(unsigned& state)
{
    state = state * 1664525u + 1013904223u;
    return state;
}

inline float randomUnit(unsigned& state)
{
    return static_cast<float>((nextRandom(state) >> 8) & 0xFFFF) / 65535.0f;
}

/// Texel from an 8-bit colour, optionally scaled.
inline Texel fromRgb(Rgb c, float scaleBy = 1.0f)
{
    return Texel{static_cast<float>(c.r) / 255.0f * scaleBy,
                 static_cast<float>(c.g) / 255.0f * scaleBy,
                 static_cast<float>(c.b) / 255.0f * scaleBy, 1.0f};
}

inline Texel mix(Texel a, Texel b, float t)
{
    return Texel{a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t,
                 a.b + (b.b - a.b) * t, 1.0f};
}

/// Fractional part, for scrolling and repeating patterns.
float fract(float v);

/// Add light to a cell, clamped. Additive so overlapping shapes brighten rather
/// than replace, which is what lets a ball sit on top of a paddle.
void addLight(Canvas& canvas, int x, int y, Rgb color, float intensity);

/// Add a soft round point of light at a subpixel position.
///
/// Antialiasing matters more here than it looks: at 32x12 a shape that snaps to
/// whole cells reads as broken rather than retro.
void addSoftPoint(Canvas& canvas, float cx, float cy, Rgb color, float intensity,
                  float radius = 1.0f);

/// Coverage of the span [lo, hi] over the unit cell starting at `cell`.
///
/// The basis of the antialiased drawing below: a shape contributes to a cell in
/// proportion to how much of it the shape covers.
float spanCoverage(int cell, float lo, float hi);

/// Axis-aligned rectangle with antialiased edges.
void drawRect(Canvas& canvas, float x0, float y0, float x1, float y1,
              Rgb color, float intensity);

}  // namespace occam::fx
