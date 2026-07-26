// The five content profiles beyond Off, Focus and Plasma. Kept separate from
// effect.cpp so the framework and the artwork do not grow into one file.

#include <algorithm>
#include <cmath>

#include "core/effect.hpp"

namespace occam {
namespace {

Texel fromRgb(Rgb c, float scaleBy = 1.0f)
{
    return Texel{static_cast<float>(c.r) / 255.0f * scaleBy,
                 static_cast<float>(c.g) / 255.0f * scaleBy,
                 static_cast<float>(c.b) / 255.0f * scaleBy, 1.0f};
}

Texel mix(Texel a, Texel b, float t)
{
    return Texel{a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t,
                 a.b + (b.b - a.b) * t, 1.0f};
}

float fract(float v) { return v - std::floor(v); }

/// Linear congruential step. Enough randomness for sparkle and spawn timing,
/// and cheap enough for the animation hot path.
unsigned nextRandom(unsigned& state)
{
    state = state * 1664525u + 1013904223u;
    return state;
}

float randomUnit(unsigned& state)
{
    return static_cast<float>((nextRandom(state) >> 8) & 0xFFFF) / 65535.0f;
}

}  // namespace

float hashNoise(int x, int y, int seed)
{
    // Integer hash scaled to 0..1. Deterministic, so a static pattern looks
    // identical every run rather than reshuffling between launches.
    unsigned h = static_cast<unsigned>(x) * 374761393u
               + static_cast<unsigned>(y) * 668265263u
               + static_cast<unsigned>(seed) * 2246822519u;
    h = (h ^ (h >> 13)) * 1274126177u;
    h ^= h >> 16;
    return static_cast<float>(h & 0xFFFFFF) / static_cast<float>(0xFFFFFF);
}

// ---------------------------------------------------------------- vaporwave

void VaporwaveEffect::render(Canvas& canvas, float t, float dt)
{
    (void)dt;

    const float width = static_cast<float>(canvas.width());
    const float height = static_cast<float>(canvas.height());

    // The sun drifts along the horizon rather than sitting still. On the
    // soundbar, which averages away all detail, that drift is the only thing
    // distinguishing this from a static gradient.
    const float sunX = 0.5f + 0.28f * std::sin(t * 0.06f);
    const float sunY = horizon_ * 0.55f;

    for (std::size_t py = 0; py < canvas.height(); ++py)
    {
        const float fy = (static_cast<float>(py) + 0.5f) / height;
        for (std::size_t px = 0; px < canvas.width(); ++px)
        {
            const float fx = (static_cast<float>(px) + 0.5f) / width;

            if (fy < horizon_)
            {
                // Sky: magenta at the horizon deepening to violet above.
                const float up = fy / horizon_;
                Texel sky = mix(fromRgb(Rgb{255, 60, 170}),
                                fromRgb(Rgb{40, 10, 90}), up);

                const float dx = fx - sunX;
                const float dy = (fy - sunY) / (horizon_ * 1.6f) * 0.5f;
                const float d = std::sqrt(dx * dx + dy * dy);
                if (d < 0.20f)
                {
                    // Banded sun, as the genre requires.
                    const float core = 1.0f - d / 0.20f;
                    const bool band = std::fmod(fy * 26.0f, 2.4f) < 1.5f;
                    sky = mix(sky, fromRgb(Rgb{255, 220, 120}),
                              core * (band ? 1.0f : 0.45f));
                }
                canvas.at(px, py) = sky;
                continue;
            }

            // Ground: a grid receding to the horizon. Perspective comes from
            // 1/z spacing, so lines bunch together as they approach it.
            const float below = (fy - horizon_) / (1.0f - horizon_);
            const float z = 1.0f / std::max(0.04f, below);

            const float rowPhase = fract(z * 0.30f - t * scroll_);
            const float rowLine = 1.0f - std::min(1.0f, rowPhase * 12.0f);

            // Verticals converge on a vanishing point straight ahead.
            const float perspectiveX = (fx - 0.5f) * z;
            const float colPhase = std::fabs(fract(perspectiveX * 0.7f + 0.5f) - 0.5f);
            const float colLine = 1.0f - std::min(1.0f, colPhase * 14.0f);

            const float line = std::max(rowLine, colLine);
            const float depthFade = 0.25f + 0.75f * below;

            canvas.at(px, py) = mix(fromRgb(Rgb{20, 5, 45}),
                                    fromRgb(Rgb{90, 255, 240}), line * depthFade);
        }
    }
}

// ------------------------------------------------------------------ circuit

void CircuitEffect::render(Canvas& canvas, float t, float dt)
{
    (void)t;

    const int w = static_cast<int>(canvas.width());
    const int h = static_cast<int>(canvas.height());

    // Static base, identical every frame. Keeping it still is what makes this
    // profile calm: all the motion belongs to the pulses.
    for (int y = 0; y < h; ++y)
    {
        for (int x = 0; x < w; ++x)
        {
            const float n = hashNoise(x, y, 7);
            const float level = n > 0.82f ? 0.26f : (n > 0.72f ? 0.13f : 0.045f);
            canvas.at(static_cast<std::size_t>(x), static_cast<std::size_t>(y)) =
                Texel{level * 0.10f, level, level * 0.92f, 1.0f};
        }
    }

    spawnTimer_ -= dt;
    if (spawnTimer_ <= 0.0f)
    {
        spawnTimer_ = 0.5f + 1.9f * randomUnit(seed_);
        for (Pulse& pulse : pulses_)
        {
            if (pulse.active)
                continue;
            pulse.track = static_cast<int>(nextRandom(seed_) % static_cast<unsigned>(h));
            pulse.position = 0.0f;
            pulse.speed = 0.25f + 0.4f * randomUnit(seed_);
            pulse.active = true;
            break;
        }
    }

    for (Pulse& pulse : pulses_)
    {
        if (!pulse.active)
            continue;
        pulse.position += pulse.speed * dt;
        if (pulse.position > 1.2f)
        {
            pulse.active = false;
            continue;
        }

        const float head = pulse.position * static_cast<float>(w);
        for (int x = 0; x < w; ++x)
        {
            // A short tail behind the head reads as direction of travel.
            const float behind = head - static_cast<float>(x);
            if (behind < 0.0f || behind > 5.0f)
                continue;
            const float intensity = 1.0f - behind / 5.0f;
            Texel& dst = canvas.at(static_cast<std::size_t>(x),
                                   static_cast<std::size_t>(pulse.track));
            dst.r = std::min(1.0f, dst.r + 0.30f * intensity);
            dst.g = std::min(1.0f, dst.g + 1.00f * intensity);
            dst.b = std::min(1.0f, dst.b + 0.90f * intensity);
        }
    }
}

// --------------------------------------------------------------------- life

LifeEffect::LifeEffect()
    : cells_(static_cast<std::size_t>(kWidth) * kHeight, 0),
      next_(static_cast<std::size_t>(kWidth) * kHeight, 0),
      age_(static_cast<std::size_t>(kWidth) * kHeight, 0.0f)
{
    // A sparse random start, so the profile is alive before anything is typed.
    for (int y = 0; y < kHeight; ++y)
        for (int x = 0; x < kWidth; ++x)
            if (hashNoise(x, y, 42) > 0.80f)
                cells_[index(x, y)] = 1;
}

std::size_t LifeEffect::index(int x, int y) const
{
    return static_cast<std::size_t>(y) * kWidth + static_cast<std::size_t>(x);
}

int LifeEffect::neighbours(int x, int y) const
{
    int count = 0;
    for (int dy = -1; dy <= 1; ++dy)
    {
        for (int dx = -1; dx <= 1; ++dx)
        {
            if (dx == 0 && dy == 0)
                continue;
            // Wrapping edges: a torus keeps gliders alive rather than losing
            // them off the side of a small board.
            const int nx = (x + dx + kWidth) % kWidth;
            const int ny = (y + dy + kHeight) % kHeight;
            count += cells_[index(nx, ny)];
        }
    }
    return count;
}

void LifeEffect::step()
{
    for (int y = 0; y < kHeight; ++y)
    {
        for (int x = 0; x < kWidth; ++x)
        {
            const int n = neighbours(x, y);
            const bool alive = cells_[index(x, y)] != 0;
            next_[index(x, y)] =
                static_cast<std::uint8_t>((alive && (n == 2 || n == 3))
                                          || (!alive && n == 3));
        }
    }
    cells_.swap(next_);
    ++generations_;

    // Left alone, Life settles into still lifes and stops being interesting.
    // A rare sprinkle keeps it moving without drowning what typing seeded.
    if (generations_ % 40 == 0)
    {
        for (int i = 0; i < 6; ++i)
        {
            const int x = static_cast<int>(nextRandom(seed_) % kWidth);
            const int y = static_cast<int>(nextRandom(seed_) % kHeight);
            cells_[index(x, y)] = 1;
        }
    }
}

void LifeEffect::onInput(const InputEvent& event)
{
    // Seed a small cluster where the key is. Typing feeds the simulation, so
    // the interaction and the artwork are the same thing rather than a flash
    // bolted onto an unrelated animation.
    const int cx = std::clamp(static_cast<int>(event.x * kWidth), 0, kWidth - 1);
    const int cy = std::clamp(static_cast<int>(event.y * kHeight), 0, kHeight - 1);
    for (int dy = -1; dy <= 1; ++dy)
    {
        for (int dx = -1; dx <= 1; ++dx)
        {
            if (randomUnit(seed_) < 0.45f)
                continue;
            const int x = (cx + dx + kWidth) % kWidth;
            const int y = (cy + dy + kHeight) % kHeight;
            cells_[index(x, y)] = 1;
        }
    }
}

void LifeEffect::render(Canvas& canvas, float t, float dt)
{
    (void)t;

    accumulator_ += dt;
    if (accumulator_ >= kStepInterval)
    {
        accumulator_ -= kStepInterval;
        step();
    }

    // Cells fade rather than pop, so a ~2.4Hz simulation does not strobe when
    // presented at 30fps.
    const float rate = std::min(1.0f, dt / 0.18f);
    for (std::size_t i = 0; i < cells_.size(); ++i)
    {
        const float target = cells_[i] != 0 ? 1.0f : 0.0f;
        age_[i] += (target - age_[i]) * rate;
    }

    for (std::size_t y = 0; y < canvas.height(); ++y)
    {
        const int gy = static_cast<int>(y * kHeight / canvas.height());
        for (std::size_t x = 0; x < canvas.width(); ++x)
        {
            const int gx = static_cast<int>(x * kWidth / canvas.width());
            const float a = age_[index(gx, gy)];
            canvas.at(x, y) =
                Texel{0.02f + 0.10f * a, 0.04f + 0.85f * a, 0.05f + 0.32f * a, 1.0f};
        }
    }
}

// --------------------------------------------------------------------- fire

FireEffect::FireEffect()
    : heat_(static_cast<std::size_t>(kWidth) * kHeight, 0.0f),
      fuel_(static_cast<std::size_t>(kWidth), 0.5f)
{
}

void FireEffect::render(Canvas& canvas, float t, float dt)
{
    (void)t;

    // Fixed-step, so the look does not change with frame rate. Bounded, so a
    // stall cannot turn into a burst of catch-up simulation.
    accumulator_ += dt;
    const float stepTime = 1.0f / 30.0f;
    for (int steps = 0; accumulator_ >= stepTime && steps < 4; ++steps)
    {
        accumulator_ -= stepTime;

        // A slow global envelope, so the fire genuinely dies down at times
        // rather than burning at full height forever. Without this the whole
        // keyboard stays lit permanently, which is too much for a work machine.
        envelopePhase_ += stepTime * 0.13f;   // a lull roughly every ~45s
        const float envelope =
            0.52f + 0.48f * std::pow(0.5f + 0.5f * std::sin(envelopePhase_), 1.1f);

        // Per-column fuel drifts rather than being redrawn each step. Reseeding
        // from scratch every frame is what made this flicker: the source was
        // pure high-frequency noise. Drifting fuel gives flames that wander and
        // gutter, and lets individual columns fall dark for a while.
        for (int x = 0; x < kWidth; ++x)
        {
            // Biased upward: an unbiased walk averages 0.5, which after the
            // envelope and threshold left almost nothing burning at all.
            const float target = 0.52f + 0.48f * randomUnit(seed_);
            fuel_[static_cast<std::size_t>(x)] +=
                (target - fuel_[static_cast<std::size_t>(x)]) * 0.07f;

            // Sub-threshold columns produce no flame at all, so there are gaps
            // along the base instead of a continuous wall of fire.
            const float f = fuel_[static_cast<std::size_t>(x)] * envelope;
            const float seedHeat = f < 0.19f ? 0.0f : (f - 0.19f) / 0.81f;

            heat_[static_cast<std::size_t>(kHeight - 1) * kWidth + x] =
                seedHeat * (0.85f + 0.15f * randomUnit(seed_));
        }

        for (int y = 0; y < kHeight - 1; ++y)
        {
            for (int x = 0; x < kWidth; ++x)
            {
                const int below = y + 1;
                const int left = (x - 1 + kWidth) % kWidth;
                const int right = (x + 1) % kWidth;
                const float sum =
                    heat_[static_cast<std::size_t>(below) * kWidth + left]
                    + heat_[static_cast<std::size_t>(below) * kWidth + x] * 2.0f
                    + heat_[static_cast<std::size_t>(below) * kWidth + right];

                const float cool = 0.050f + 0.040f * randomUnit(seed_);
                heat_[static_cast<std::size_t>(y) * kWidth + x] =
                    std::max(0.0f, sum * 0.25f - cool);
            }
        }
    }

    for (std::size_t y = 0; y < canvas.height(); ++y)
    {
        const int gy = static_cast<int>(y * kHeight / canvas.height());
        for (std::size_t x = 0; x < canvas.width(); ++x)
        {
            const int gx = static_cast<int>(x * kWidth / canvas.width());
            const float heat = std::clamp(
                heat_[static_cast<std::size_t>(gy) * kWidth + gx], 0.0f, 1.0f);

            // Black to red to orange to yellow to white: the classic ramp, and
            // soft enough that it survives the soundbar averaging it.
            Texel c;
            if (heat < 0.35f)
                c = mix(fromRgb(Rgb{0, 0, 0}), fromRgb(Rgb{160, 20, 0}), heat / 0.35f);
            else if (heat < 0.65f)
                c = mix(fromRgb(Rgb{160, 20, 0}), fromRgb(Rgb{255, 120, 10}),
                        (heat - 0.35f) / 0.30f);
            else if (heat < 0.88f)
                c = mix(fromRgb(Rgb{255, 120, 10}), fromRgb(Rgb{255, 210, 60}),
                        (heat - 0.65f) / 0.23f);
            else
                c = mix(fromRgb(Rgb{255, 210, 60}), fromRgb(Rgb{255, 250, 220}),
                        (heat - 0.88f) / 0.12f);
            canvas.at(x, y) = c;
        }
    }
}

// ---------------------------------------------------------------- metaballs

void MetaballsEffect::render(Canvas& canvas, float t, float dt)
{
    (void)dt;

    // Three blobs on slow Lissajous paths: they drift and merge without ever
    // repeating exactly, which is what keeps it watchable but ignorable.
    struct Ball { float x; float y; float r; };
    const Ball balls[3] = {
        {0.5f + 0.34f * std::sin(t * 0.13f),
         0.5f + 0.30f * std::cos(t * 0.17f), 0.145f},
        {0.5f + 0.30f * std::sin(t * 0.09f + 2.1f),
         0.5f + 0.26f * std::cos(t * 0.21f + 1.3f), 0.120f},
        {0.5f + 0.26f * std::sin(t * 0.23f + 4.2f),
         0.5f + 0.22f * std::cos(t * 0.11f + 3.7f), 0.098f},
    };

    const float aspect = static_cast<float>(canvas.width())
                       / static_cast<float>(canvas.height());

    for (std::size_t py = 0; py < canvas.height(); ++py)
    {
        const float fy = (static_cast<float>(py) + 0.5f)
                       / static_cast<float>(canvas.height());
        for (std::size_t px = 0; px < canvas.width(); ++px)
        {
            const float fx = (static_cast<float>(px) + 0.5f)
                           / static_cast<float>(canvas.width());

            // Standard metaball field: blobs bulge toward each other and merge
            // smoothly as they approach, which is the whole appeal.
            float field = 0.0f;
            for (const Ball& ball : balls)
            {
                const float dx = fx - ball.x;
                const float dy = (fy - ball.y) / aspect;
                field += ball.r * ball.r / (dx * dx + dy * dy + 0.0008f);
            }

            // Threshold around the classic iso-surface at field == 1 instead of
            // scaling the raw field. Scaling spread brightness across the whole
            // canvas, so the blobs had no edge and read as a wash rather than
            // as objects. A narrow band either side of the surface gives them a
            // definite boundary while still merging smoothly when they meet.
            constexpr float kSurfaceIn = 0.80f;
            constexpr float kSurfaceOut = 1.75f;
            const float v = std::clamp((field - kSurfaceIn) / (kSurfaceOut - kSurfaceIn),
                                       0.0f, 1.0f);
            const float shaped = v * v * (3.0f - 2.0f * v);  // smoothstep

            // A faint halo outside the surface keeps them from looking cut out
            // of black, without lighting the whole field.
            const float halo = std::clamp(field * 0.16f, 0.0f, 0.14f);
            const float value = std::min(1.0f, halo + shaped * 0.92f);

            canvas.at(px, py) =
                fromRgb(fromHsv(0.78f - shaped * 0.22f, 0.78f, value));
        }
    }
}

}  // namespace occam
