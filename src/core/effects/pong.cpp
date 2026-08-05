#include "core/effects/pong.hpp"

#include <algorithm>
#include <cmath>

#include "core/effects/util.hpp"
#include "core/layout.hpp"

namespace occam {

namespace {

constexpr float kFieldTop = layout::kKeyboardTop;
constexpr float kPaddleInset = 1.6f;
constexpr float kThicknessHorizontal = 1.5f;
constexpr float kThicknessVertical = 1.0f;
constexpr float kBallRadius = 0.62f;
constexpr float kCrossSeconds = 3.3f;
constexpr float kPaddleFractionHorizontal = 0.24f;
constexpr float kPaddleFractionVertical = 0.17f;
constexpr float kPaddleLevelHorizontal = 0.90f;
constexpr float kPaddleLevelVertical = 0.45f;
constexpr Rgb kBallColor{240, 245, 235};
constexpr Rgb kLowColor{120, 220, 235};
constexpr Rgb kHighColor{255, 190, 120};
constexpr Rgb kNetColor{40, 55, 60};

/// The ball: a soft disc, drawn on top of everything else so it stays the
/// brightest thing on the field.
void drawBall(Canvas& canvas, float cx, float cy, Rgb color)
{
    fx::addSoftPoint(canvas, cx, cy, color, 1.0f, kBallRadius + 0.5f);
}

/// One trail sample: the same soft point, dimmer.
void addLightAt(Canvas& canvas, float cx, float cy, Rgb color, float intensity)
{
    fx::addSoftPoint(canvas, cx, cy, color, intensity, 1.0f);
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
    ballAcross_ = 0.35f + 0.3f * fx::randomUnit(seed_);

    // Keep the across component modest so rallies stay long and legible rather
    // than pinballing off the side walls.
    const float angle = (fx::randomUnit(seed_) - 0.5f) * 0.9f;
    velAlong_ = towardHigh ? 1.0f : -1.0f;
    velAcross_ = angle;

    const float length = std::sqrt(velAlong_ * velAlong_ + velAcross_ * velAcross_);
    velAlong_ /= length;
    velAcross_ /= length;

    // Fresh aim error each rally: sometimes a paddle is simply going to miss,
    // and a rally that never ends has no events in it.
    lowError_ = (fx::randomUnit(seed_) - 0.5f) * 2.4f;
    highError_ = (fx::randomUnit(seed_) - 0.5f) * 2.4f;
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
            fx::drawRect(canvas, c0, a0 + fieldTop, c1, a1 + fieldTop,
                     color, intensity);
        else
            fx::drawRect(canvas, a0, c0 + fieldTop, a1, c1 + fieldTop,
                     color, intensity);
    };

    // Centre net: dashed, dim, static. It frames the field without competing
    // with the ball for attention.
    //
    // Snapped to a whole cell. The true centre of an even-width field is a cell
    // *boundary*, so a one-cell line centred there splits its coverage across
    // two cells and renders as a pair of half-bright columns -- which reads as
    // speckle rather than as a line, and at half brightness on a net already
    // this dim it is barely there at all. Half a cell off-centre is invisible.
    const float netA = std::floor(along * 0.5f);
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
            fx::addLight(canvas, x, y, tint,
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
                fx::addLight(canvas, x, y, color, amount * edge * edge * 0.35f);
            }
        }
    };
    flash(flashLow_, kLowColor, true);
    flash(flashHigh_, kHighColor, false);
}

}  // namespace occam
