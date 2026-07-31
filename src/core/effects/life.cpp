#include "core/effects/life.hpp"

#include <algorithm>
#include <cmath>

#include "core/effects/util.hpp"

namespace occam {

LifeEffect::LifeEffect()
    : cells_(static_cast<std::size_t>(kWidth) * kHeight, 0),
      next_(static_cast<std::size_t>(kWidth) * kHeight, 0),
      age_(static_cast<std::size_t>(kWidth) * kHeight, 0.0f)
{
    // A sparse random start, so the profile is alive before anything is typed.
    for (int y = 0; y < kHeight; ++y)
        for (int x = 0; x < kWidth; ++x)
            if (fx::hashNoise(x, y, 42) > 0.80f)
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
            const int x = static_cast<int>(fx::nextRandom(seed_) % kWidth);
            const int y = static_cast<int>(fx::nextRandom(seed_) % kHeight);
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
            if (fx::randomUnit(seed_) < 0.45f)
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

}  // namespace occam
