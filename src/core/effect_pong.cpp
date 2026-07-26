// Pong. Its own translation unit because it is the only effect with real
// simulation state and collision handling rather than a field evaluated per
// pixel.

#include <algorithm>
#include <cmath>

#include "core/effect.hpp"

namespace occam {
namespace {

// Field geometry, in canvas cells. The paddles sit inset from the edges so they
// are visible rather than clipped by the first and last column.
constexpr float kPaddleInset = 1.6f;
constexpr float kPaddleHalfHeight = 1.6f;
constexpr float kPaddleHalfWidth = 0.45f;
constexpr float kBallRadius = 0.62f;

/// Cells per second. Slow on purpose: a rally should take several seconds.
constexpr float kBallSpeed = 6.2f;
constexpr float kPaddleSpeed = 5.0f;

// Classic monochrome, but each side gets a slight tint so the two ends of the
// desk are distinguishable and the whole thing is not pure white.
constexpr Rgb kBallColor{240, 245, 235};
constexpr Rgb kLeftColor{120, 220, 235};
constexpr Rgb kRightColor{255, 190, 120};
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

/// Add light to a cell, clamping. Everything here composites additively so
/// overlapping shapes brighten rather than replace.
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
/// This is the whole antialiasing story: a shape contributes to a cell in
/// proportion to how much of it the shape covers, so a ball at x=4.3 lights
/// cell 4 strongly and cell 5 faintly instead of snapping between them.
float spanCoverage(int cell, float lo, float hi)
{
    const float left = std::max(lo, static_cast<float>(cell));
    const float right = std::min(hi, static_cast<float>(cell) + 1.0f);
    return std::max(0.0f, right - left);
}

/// Draw an axis-aligned rectangle with antialiased edges.
void drawRect(Canvas& canvas, float x0, float y0, float x1, float y1,
              Rgb color, float intensity)
{
    const int firstX = static_cast<int>(std::floor(x0));
    const int lastX = static_cast<int>(std::ceil(x1));
    const int firstY = static_cast<int>(std::floor(y0));
    const int lastY = static_cast<int>(std::ceil(y1));

    for (int y = firstY; y <= lastY; ++y)
    {
        const float cy = spanCoverage(y, y0, y1);
        if (cy <= 0.0f)
            continue;
        for (int x = firstX; x <= lastX; ++x)
            addLight(canvas, x, y, color, cy * spanCoverage(x, x0, x1) * intensity);
    }
}

/// Draw a soft round ball. Sampled rather than analytic: exact circle-cell
/// coverage is fiddly and this is two pixels wide.
void drawBall(Canvas& canvas, float cx, float cy, float radius, Rgb color)
{
    const int first = static_cast<int>(std::floor(cx - radius - 1.0f));
    const int last = static_cast<int>(std::ceil(cx + radius + 1.0f));
    const int firstY = static_cast<int>(std::floor(cy - radius - 1.0f));
    const int lastY = static_cast<int>(std::ceil(cy + radius + 1.0f));

    for (int y = firstY; y <= lastY; ++y)
    {
        for (int x = first; x <= last; ++x)
        {
            // Distance from the cell centre, softened across one cell so the
            // ball has a lit core and a faint rim.
            const float dx = (static_cast<float>(x) + 0.5f) - cx;
            const float dy = (static_cast<float>(y) + 0.5f) - cy;
            const float d = std::sqrt(dx * dx + dy * dy);
            const float coverage = std::clamp((radius + 0.5f - d) / 1.0f, 0.0f, 1.0f);
            addLight(canvas, x, y, color, coverage);
        }
    }
}

}  // namespace

PongEffect::PongEffect()
{
    serve(true);
}

void PongEffect::serve(bool towardRight)
{
    ballX_ = 0.5f;
    ballY_ = 0.35f + 0.3f * randomUnit(seed_);

    // Keep the vertical component modest so rallies stay long and legible
    // rather than pinballing off the top and bottom.
    const float angle = (randomUnit(seed_) - 0.5f) * 0.9f;
    velX_ = towardRight ? 1.0f : -1.0f;
    velY_ = angle;

    const float length = std::sqrt(velX_ * velX_ + velY_ * velY_);
    velX_ /= length;
    velY_ /= length;

    // Fresh aim error each rally: sometimes a paddle is simply going to miss.
    leftError_ = (randomUnit(seed_) - 0.5f) * 2.4f;
    rightError_ = (randomUnit(seed_) - 0.5f) * 2.4f;
}

void PongEffect::step(float dt, float width, float height)
{
    flashLeft_ = std::max(0.0f, flashLeft_ - dt * 2.0f);
    flashRight_ = std::max(0.0f, flashRight_ - dt * 2.0f);

    float x = ballX_ * width;
    float y = ballY_ * height;
    x += velX_ * kBallSpeed * dt;
    y += velY_ * kBallSpeed * dt;

    // Walls.
    if (y < kBallRadius)
    {
        y = kBallRadius;
        velY_ = std::fabs(velY_);
    }
    else if (y > height - kBallRadius)
    {
        y = height - kBallRadius;
        velY_ = -std::fabs(velY_);
    }

    const float leftX = kPaddleInset;
    const float rightX = width - kPaddleInset;
    const float leftY = leftPaddle_ * height;
    const float rightY = rightPaddle_ * height;

    // Paddle collisions. Contact point steers the bounce, as in the original:
    // hitting the end of a paddle sends the ball off at a sharper angle.
    if (velX_ < 0.0f && x - kBallRadius <= leftX + kPaddleHalfWidth
        && x > leftX - 1.0f)
    {
        if (std::fabs(y - leftY) <= kPaddleHalfHeight + kBallRadius)
        {
            x = leftX + kPaddleHalfWidth + kBallRadius;
            velX_ = std::fabs(velX_);
            velY_ += (y - leftY) / kPaddleHalfHeight * 0.35f;
        }
    }
    else if (velX_ > 0.0f && x + kBallRadius >= rightX - kPaddleHalfWidth
             && x < rightX + 1.0f)
    {
        if (std::fabs(y - rightY) <= kPaddleHalfHeight + kBallRadius)
        {
            x = rightX - kPaddleHalfWidth - kBallRadius;
            velX_ = -std::fabs(velX_);
            velY_ += (y - rightY) / kPaddleHalfHeight * 0.35f;
        }
    }

    const float length = std::sqrt(velX_ * velX_ + velY_ * velY_);
    velX_ /= length;
    velY_ /= length;

    // Scoring: flash the side that conceded, then serve toward them.
    if (x < -1.0f)
    {
        flashLeft_ = 1.0f;
        serve(false);
        return;
    }
    if (x > width + 1.0f)
    {
        flashRight_ = 1.0f;
        serve(true);
        return;
    }

    ballX_ = x / width;
    ballY_ = y / height;

    // Paddles chase the ball, but only the one it is heading toward bothers;
    // the other drifts back to the middle. Each carries a per-rally aim error,
    // which is what makes points happen at all.
    const auto chase = [&](float& paddle, bool active, float error) {
        const float target = active
            ? std::clamp((ballY_ * height + error) / height, 0.0f, 1.0f)
            : 0.5f;
        const float maxStep = kPaddleSpeed * dt / height;
        const float delta = std::clamp(target - paddle, -maxStep, maxStep);
        paddle = std::clamp(paddle + delta, kPaddleHalfHeight / height,
                            1.0f - kPaddleHalfHeight / height);
    };
    chase(leftPaddle_, velX_ < 0.0f, leftError_);
    chase(rightPaddle_, velX_ > 0.0f, rightError_);
}

void PongEffect::render(Canvas& canvas, float t, float dt)
{
    (void)t;

    const float width = static_cast<float>(canvas.width());
    const float height = static_cast<float>(canvas.height());

    // Fixed substeps: collision against thin paddles is unreliable if a single
    // frame can carry the ball past one, and dt varies with the tick rate.
    float remaining = std::min(dt, 0.25f);
    while (remaining > 0.0f)
    {
        const float slice = std::min(remaining, 1.0f / 120.0f);
        step(slice, width, height);
        remaining -= slice;
    }

    canvas.clear(Texel{0.008f, 0.012f, 0.014f, 1.0f});

    // Centre net: dashed, dim, and static -- it frames the field without
    // competing with the ball for attention.
    const float netX = width * 0.5f - 0.5f;
    for (int y = 0; y < static_cast<int>(height); ++y)
        if ((y & 1) == 0)
            drawRect(canvas, netX, static_cast<float>(y) + 0.15f,
                     netX + 1.0f, static_cast<float>(y) + 0.85f, kNetColor, 1.0f);

    const float leftY = leftPaddle_ * height;
    const float rightY = rightPaddle_ * height;

    drawRect(canvas, kPaddleInset - kPaddleHalfWidth, leftY - kPaddleHalfHeight,
             kPaddleInset + kPaddleHalfWidth, leftY + kPaddleHalfHeight,
             kLeftColor, 0.85f);
    drawRect(canvas, width - kPaddleInset - kPaddleHalfWidth,
             rightY - kPaddleHalfHeight,
             width - kPaddleInset + kPaddleHalfWidth,
             rightY + kPaddleHalfHeight, kRightColor, 0.85f);

    drawBall(canvas, ballX_ * width, ballY_ * height, kBallRadius, kBallColor);

    // A conceded point washes that end of the field briefly. This is the only
    // moment the effect raises its voice, which is what makes it register.
    const auto flash = [&](float amount, Rgb color, bool leftSide) {
        if (amount <= 0.0f)
            return;
        for (int y = 0; y < static_cast<int>(height); ++y)
        {
            for (int x = 0; x < static_cast<int>(width); ++x)
            {
                const float edge = leftSide
                    ? 1.0f - static_cast<float>(x) / width
                    : static_cast<float>(x) / width;
                addLight(canvas, x, y, color, amount * edge * edge * 0.35f);
            }
        }
    };
    flash(flashLeft_, kLeftColor, true);
    flash(flashRight_, kRightColor, false);
}

}  // namespace occam
