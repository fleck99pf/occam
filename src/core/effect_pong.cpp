// Pong. Its own translation unit because it is the only effect with real
// simulation state and collision handling rather than a field evaluated per
// pixel.
//
// The simulation runs in "along" (paddle to paddle) and "across" axes rather
// than x and y, so one body of code serves both orientations. The canvas is
// 32x12, so the two axes are nothing alike -- speed and paddle size are derived
// from the field's dimensions rather than hardcoded, or vertical play would be
// a frantic 12-cell scramble against horizontal's leisurely 32.

#include <algorithm>
#include <cmath>

#include "core/effect.hpp"
#include "core/layout.hpp"

namespace occam {
namespace {

/// Top of the playfield: the keyboard's band, from the shared desk layout.
///
/// The game is confined to the keyboard's rows. The soundbar is a diffuse
/// reflector and cannot render a paddle -- an edge that crisp becomes a smear --
/// so it gets a derived signal instead, per the rule in CLAUDE.md that cellular
/// or spatially sharp effects must summarise for the bar rather than downsample
/// onto it.
constexpr float kFieldTop = layout::kKeyboardTop;

constexpr float kPaddleInset = 1.6f;
/// Paddle thickness, per orientation, in cells across the along-axis.
///
/// Horizontal paddles are thin bars on a 32-cell axis and were losing against
/// vertical's 11-cell-wide ones, so they are deliberately chunkier.
constexpr float kThicknessHorizontal = 1.5f;
constexpr float kThicknessVertical = 1.0f;
constexpr float kBallRadius = 0.62f;

/// Seconds for the ball to cross the field, whichever axis that is.
///
/// Expressing pace as a duration rather than cells-per-second is what keeps the
/// two orientations feeling alike despite one having under half the run length.
constexpr float kCrossSeconds = 3.3f;

/// Paddle length as a fraction of the across-axis. Vertical gets a little more,
/// since its paddles span the wide axis and read as thinner.
constexpr float kPaddleFractionHorizontal = 0.24f;
constexpr float kPaddleFractionVertical = 0.17f;

/// Paddle brightness, per orientation. Vertical paddles cover roughly five
/// times the area, so equal brightness makes them drown the ball -- the thing
/// the eye actually needs to follow.
constexpr float kPaddleLevelHorizontal = 0.90f;
constexpr float kPaddleLevelVertical = 0.45f;

constexpr Rgb kBallColor{240, 245, 235};
constexpr Rgb kLowColor{120, 220, 235};
constexpr Rgb kHighColor{255, 190, 120};
constexpr Rgb kNetColor{40, 55, 60};

unsigned nextRandom(unsigned& state)
{
    state = state * 1664525u + 1013904223u;
    return state;
}

float randomUnit(unsigned& state)
{
    return static_cast<float>((nextRandom(state) >> 8) & 0xFFFF) / 65535.0f;
}

void addLight(Canvas& canvas, int x, int y, Rgb color, float intensity)
{
    if (intensity <= 0.0f || x < 0 || y < 0
        || x >= static_cast<int>(canvas.width())
        || y >= static_cast<int>(canvas.height()))
        return;

    Texel& dst = canvas.at(static_cast<std::size_t>(x), static_cast<std::size_t>(y));
    dst.r = std::min(1.0f, dst.r + color.r / 255.0f * intensity);
    dst.g = std::min(1.0f, dst.g + color.g / 255.0f * intensity);
    dst.b = std::min(1.0f, dst.b + color.b / 255.0f * intensity);
    dst.a = 1.0f;
}

/// Coverage of the span [lo, hi] over the unit cell starting at `cell`.
///
/// The whole antialiasing story: a shape contributes to a cell in proportion to
/// how much of it the shape covers, so a ball at 4.3 lights cell 4 strongly and
/// cell 5 faintly instead of snapping between them.
float spanCoverage(int cell, float lo, float hi)
{
    const float left = std::max(lo, static_cast<float>(cell));
    const float right = std::min(hi, static_cast<float>(cell) + 1.0f);
    return std::max(0.0f, right - left);
}

void drawRect(Canvas& canvas, float x0, float y0, float x1, float y1,
              Rgb color, float intensity)
{
    for (int y = static_cast<int>(std::floor(y0));
         y <= static_cast<int>(std::ceil(y1)); ++y)
    {
        const float cy = spanCoverage(y, y0, y1);
        if (cy <= 0.0f)
            continue;
        for (int x = static_cast<int>(std::floor(x0));
             x <= static_cast<int>(std::ceil(x1)); ++x)
            addLight(canvas, x, y, color, cy * spanCoverage(x, x0, x1) * intensity);
    }
}

/// Add a soft point of light at a subpixel position, for trail samples.
void addLightAt(Canvas& canvas, float cx, float cy, Rgb color, float intensity)
{
    for (int y = static_cast<int>(std::floor(cy - 1.0f));
         y <= static_cast<int>(std::ceil(cy + 1.0f)); ++y)
    {
        for (int x = static_cast<int>(std::floor(cx - 1.0f));
             x <= static_cast<int>(std::ceil(cx + 1.0f)); ++x)
        {
            const float dx = (static_cast<float>(x) + 0.5f) - cx;
            const float dy = (static_cast<float>(y) + 0.5f) - cy;
            const float d = std::sqrt(dx * dx + dy * dy);
            addLight(canvas, x, y, color,
                     std::clamp(1.0f - d, 0.0f, 1.0f) * intensity);
        }
    }
}

void drawBall(Canvas& canvas, float cx, float cy, Rgb color)
{
    for (int y = static_cast<int>(std::floor(cy - kBallRadius - 1.0f));
         y <= static_cast<int>(std::ceil(cy + kBallRadius + 1.0f)); ++y)
    {
        for (int x = static_cast<int>(std::floor(cx - kBallRadius - 1.0f));
             x <= static_cast<int>(std::ceil(cx + kBallRadius + 1.0f)); ++x)
        {
            const float dx = (static_cast<float>(x) + 0.5f) - cx;
            const float dy = (static_cast<float>(y) + 0.5f) - cy;
            const float d = std::sqrt(dx * dx + dy * dy);
            addLight(canvas, x, y, color,
                     std::clamp(kBallRadius + 0.5f - d, 0.0f, 1.0f));
        }
    }
}

}  // namespace

PongEffect::PongEffect(Orientation orientation)
    : orientation_(orientation)
{
    serve(true);
}

void PongEffect::serve(bool towardHigh)
{
    ballAlong_ = 0.5f;
    ballAcross_ = 0.35f + 0.3f * randomUnit(seed_);

    // Keep the across component modest so rallies stay long and legible rather
    // than pinballing off the side walls.
    const float angle = (randomUnit(seed_) - 0.5f) * 0.9f;
    velAlong_ = towardHigh ? 1.0f : -1.0f;
    velAcross_ = angle;

    const float length = std::sqrt(velAlong_ * velAlong_ + velAcross_ * velAcross_);
    velAlong_ /= length;
    velAcross_ /= length;

    // Fresh aim error each rally: sometimes a paddle is simply going to miss,
    // and a rally that never ends has no events in it.
    lowError_ = (randomUnit(seed_) - 0.5f) * 2.4f;
    highError_ = (randomUnit(seed_) - 0.5f) * 2.4f;
}

void PongEffect::step(float dt, float along, float across)
{
    flashLow_ = std::max(0.0f, flashLow_ - dt * 2.0f);
    flashHigh_ = std::max(0.0f, flashHigh_ - dt * 2.0f);

    const bool vertical = orientation_ == Orientation::Vertical;
    const float speed = along / kCrossSeconds;
    const float paddleHalf = across * (vertical ? kPaddleFractionVertical
                                                : kPaddleFractionHorizontal);
    const float thickness = vertical ? kThicknessVertical : kThicknessHorizontal;

    float a = ballAlong_ * along + velAlong_ * speed * dt;
    float c = ballAcross_ * across + velAcross_ * speed * dt;

    // Side walls.
    if (c < kBallRadius)
    {
        c = kBallRadius;
        velAcross_ = std::fabs(velAcross_);
    }
    else if (c > across - kBallRadius)
    {
        c = across - kBallRadius;
        velAcross_ = -std::fabs(velAcross_);
    }

    const float lowA = kPaddleInset;
    const float highA = along - kPaddleInset;
    const float lowC = lowPaddle_ * across;
    const float highC = highPaddle_ * across;

    // Paddle collisions. Contact point steers the bounce, as in the original:
    // catching the ball on the end of a paddle sends it off at a sharper angle.
    if (velAlong_ < 0.0f && a - kBallRadius <= lowA + thickness * 0.5f
        && a > lowA - 1.0f
        && std::fabs(c - lowC) <= paddleHalf + kBallRadius)
    {
        a = lowA + thickness * 0.5f + kBallRadius;
        velAlong_ = std::fabs(velAlong_);
        velAcross_ += (c - lowC) / paddleHalf * 0.35f;
    }
    else if (velAlong_ > 0.0f && a + kBallRadius >= highA - thickness * 0.5f
             && a < highA + 1.0f
             && std::fabs(c - highC) <= paddleHalf + kBallRadius)
    {
        a = highA - thickness * 0.5f - kBallRadius;
        velAlong_ = -std::fabs(velAlong_);
        velAcross_ += (c - highC) / paddleHalf * 0.35f;
    }

    const float length = std::sqrt(velAlong_ * velAlong_ + velAcross_ * velAcross_);
    velAlong_ /= length;
    velAcross_ /= length;

    if (a < -1.0f)
    {
        flashLow_ = 1.0f;
        serve(false);
        return;
    }
    if (a > along + 1.0f)
    {
        flashHigh_ = 1.0f;
        serve(true);
        return;
    }

    ballAlong_ = a / along;
    ballAcross_ = c / across;

    // Only the paddle the ball is heading toward bothers to chase; the other
    // drifts back to the middle.
    const auto chase = [&](float& paddle, bool active, float error) {
        const float target = active
            ? std::clamp((ballAcross_ * across + error) / across, 0.0f, 1.0f)
            : 0.5f;
        const float maxStep = (across / kCrossSeconds) * 0.85f * dt / across;
        paddle = std::clamp(paddle + std::clamp(target - paddle, -maxStep, maxStep),
                            paddleHalf / across, 1.0f - paddleHalf / across);
    };
    chase(lowPaddle_, velAlong_ < 0.0f, lowError_);
    chase(highPaddle_, velAlong_ > 0.0f, highError_);
}

void PongEffect::render(Canvas& canvas, float t, float dt)
{
    (void)t;

    const bool vertical = orientation_ == Orientation::Vertical;
    const float width = static_cast<float>(canvas.width());
    const float height = static_cast<float>(canvas.height());

    // The playfield is the keyboard's band only, never the full canvas.
    const float fieldTop = height * kFieldTop;
    const float fieldHeight = height - fieldTop;

    const float along = vertical ? fieldHeight : width;
    const float across = vertical ? width : fieldHeight;

    // Fixed substeps: a thin paddle is easy to tunnel through when a single
    // frame can carry the ball past it, and dt varies with the tick rate.
    float remaining = std::min(dt, 0.25f);
    while (remaining > 0.0f)
    {
        const float slice = std::min(remaining, 1.0f / 120.0f);
        step(slice, along, across);
        remaining -= slice;
    }

    canvas.clear(Texel{0.008f, 0.012f, 0.014f, 1.0f});

    const float paddleHalf = across * (vertical ? kPaddleFractionVertical
                                                : kPaddleFractionHorizontal);
    const float thickness = vertical ? kThicknessVertical : kThicknessHorizontal;

    // Vertical paddles cover roughly five times the area of horizontal ones, so
    // equal brightness lets them drown out the ball -- the one thing the eye
    // actually needs to follow.
    const float paddleLevel = vertical ? kPaddleLevelVertical
                                       : kPaddleLevelHorizontal;

    // Map along/across back to x/y only here, at draw time.
    // Map along/across to x/y, then shift down into the keyboard band.
    const auto rect = [&](float a0, float c0, float a1, float c1,
                          Rgb color, float intensity) {
        if (vertical)
            drawRect(canvas, c0, a0 + fieldTop, c1, a1 + fieldTop,
                     color, intensity);
        else
            drawRect(canvas, a0, c0 + fieldTop, a1, c1 + fieldTop,
                     color, intensity);
    };

    // Centre net: dashed, dim, static. It frames the field without competing
    // with the ball for attention.
    const float netA = along * 0.5f - 0.5f;
    for (int i = 0; i < static_cast<int>(across); ++i)
        if ((i & 1) == 0)
            rect(netA, static_cast<float>(i) + 0.15f,
                 netA + 1.0f, static_cast<float>(i) + 0.85f, kNetColor, 1.0f);

    rect(kPaddleInset - thickness * 0.5f, lowPaddle_ * across - paddleHalf,
         kPaddleInset + thickness * 0.5f, lowPaddle_ * across + paddleHalf,
         kLowColor, paddleLevel);
    rect(along - kPaddleInset - thickness * 0.5f,
         highPaddle_ * across - paddleHalf,
         along - kPaddleInset + thickness * 0.5f,
         highPaddle_ * across + paddleHalf, kHighColor, paddleLevel);

    const float ballA = ballAlong_ * along;
    const float ballC = ballAcross_ * across;
    const float ballScreenX = vertical ? ballC : ballA;
    const float ballScreenY = (vertical ? ballA : ballC) + fieldTop;

    // Record the position, then draw the tail oldest-first so the ball itself
    // lands on top and stays the brightest thing on the field.
    if (trailCount_ < kTrailLength)
    {
        trailX_[trailCount_] = ballScreenX;
        trailY_[trailCount_] = ballScreenY;
        ++trailCount_;
    }
    else
    {
        for (int i = 0; i + 1 < kTrailLength; ++i)
        {
            trailX_[i] = trailX_[i + 1];
            trailY_[i] = trailY_[i + 1];
        }
        trailX_[kTrailLength - 1] = ballScreenX;
        trailY_[kTrailLength - 1] = ballScreenY;
    }

    for (int i = 0; i + 1 < trailCount_; ++i)
    {
        // A serve teleports the ball to the centre; without this the tail draws
        // a bright streak across the whole field on every point.
        const float dx = trailX_[i + 1] - trailX_[i];
        const float dy = trailY_[i + 1] - trailY_[i];
        if (dx * dx + dy * dy > 9.0f)
            continue;

        const float age = static_cast<float>(i + 1) / static_cast<float>(trailCount_);
        addLightAt(canvas, trailX_[i], trailY_[i], kBallColor, age * age * 0.45f);
    }

    drawBall(canvas, ballScreenX, ballScreenY, kBallColor);

    // The soundbar's band carries a derived signal rather than any part of the
    // field: a soft glow tracking the ball's horizontal position, brightening
    // as it nears either end. On a diffuse bar that reads as "where the play
    // is", which is the most a wash can honestly convey.
    const float progress = vertical ? ballAcross_ : ballAlong_;
    const float tension = std::fabs(progress - 0.5f) * 2.0f;
    for (int y = 0; y < static_cast<int>(fieldTop) + 1; ++y)
    {
        // Fade out toward the field, so the two bands do not appear joined.
        const float depth =
            1.0f - static_cast<float>(y) / std::max(1.0f, fieldTop);
        for (int x = 0; x < static_cast<int>(width); ++x)
        {
            const float dx = ((static_cast<float>(x) + 0.5f) - ballScreenX) / width;
            const float glow = std::exp(-dx * dx * 26.0f);
            const Rgb tint = progress < 0.5f ? kLowColor : kHighColor;
            addLight(canvas, x, y, tint,
                     glow * depth * (0.22f + 0.30f * tension));
        }
    }

    // A conceded point washes that end of the field briefly -- the only moment
    // the effect raises its voice, which is what makes it register.
    const auto flash = [&](float amount, Rgb color, bool lowEnd) {
        if (amount <= 0.0f)
            return;
        for (int y = 0; y < static_cast<int>(height); ++y)
        {
            for (int x = 0; x < static_cast<int>(width); ++x)
            {
                const float position = vertical
                    ? static_cast<float>(y) / height
                    : static_cast<float>(x) / width;
                const float edge = lowEnd ? 1.0f - position : position;
                addLight(canvas, x, y, color, amount * edge * edge * 0.35f);
            }
        }
    };
    flash(flashLow_, kLowColor, true);
    flash(flashHigh_, kHighColor, false);
}

}  // namespace occam
