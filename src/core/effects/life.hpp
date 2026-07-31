#pragma once

#include <cstdint>
#include <vector>

#include "core/effects/effect.hpp"

namespace occam {

/// Conway's Game of Life, seeded by typing.
///
/// 6x22 is a genuinely good size for Life rather than a compromise, and
/// keypresses seeding live cells means typing feeds the simulation: the
/// interaction and the artwork are the same thing. Settles into still lifes and
/// blinkers when left alone.
class LifeEffect final : public IEffect
{
public:
    LifeEffect();

    const char* name() const override { return "life"; }
    void render(Canvas& canvas, float t, float dt) override;
    void onInput(const InputEvent& event) override;
    int preferredTickHz() const override { return 30; }
    Rgb accent() const override { return Rgb{125, 220, 80}; }

    Reaction reaction() const override
    {
        Reaction r;
        r.enabled = true;
        r.color = Rgb{200, 255, 210};
        r.radius = 0.07f;
        r.duration = 0.25f;
        r.blend = BlendMode::Add;
        return r;
    }

private:
    void step();
    std::size_t index(int x, int y) const;
    int neighbours(int x, int y) const;

    static constexpr int kWidth = 32;
    static constexpr int kHeight = 12;
    static constexpr float kStepInterval = 0.42f;  ///< Slow enough to follow.

    std::vector<std::uint8_t> cells_;
    std::vector<std::uint8_t> next_;
    std::vector<float> age_;      ///< Fades a cell in and out between steps.
    float accumulator_ = 0.0f;
    unsigned seed_ = 0x1234567u;
    int generations_ = 0;
};

}  // namespace occam
