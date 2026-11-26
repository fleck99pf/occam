#pragma once

#include "core/effects/effect.hpp"

namespace occam {

/// A calm winter night: snow drifting down, settling in a bank along the
/// keyboard's bottom row, and now and then a sleigh crossing the top row.
///
/// Each device shows the part it can render:
///   - The keyboard gets the flakes, the bank and the sleigh. A flake is at
///     least a key wide, or bilinear point sampling smears it between keys into
///     a general brightening (the Fireworks starfield lesson).
///   - The soundbar carries cold moonlight, and a warm streak that follows the
///     sleigh's column -- horizontal position is the one thing it can show.
///   - The mouse takes the overall tint.
///
/// The bank melts in proportion to its depth, so it settles at an equilibrium a
/// little under a key row deep instead of slowly filling the keyboard.
class SnowfallEffect final : public IEffect
{
public:
    explicit SnowfallEffect(unsigned seed = 0x51A7E5u);

    const char* name() const override { return "snowfall"; }
    void render(Canvas& canvas, float t, float dt) override;
    void onInput(const InputEvent& event) override;
    int preferredTickHz() const override { return 30; }
    Rgb accent() const override { return Rgb{170, 210, 255}; }

    Reaction reaction() const override
    {
        Reaction r;
        r.enabled = true;
        r.color = Rgb{190, 220, 255};
        r.radius = 0.10f;
        r.duration = 0.40f;
        r.softness = 1.8f;
        r.blend = BlendMode::Add;
        return r;
    }

    /// Observation for tests.
    int liveFlakes() const;
    int livePuffFlakes() const;
    float maxBankDepth() const;
    bool sleighActive() const { return sleigh_.active; }

    /// Start a crossing now. The same path the timer takes.
    void startSleigh();

private:
    static constexpr int kFlakeCount = 48;
    static constexpr int kMaxPuffs = 12;  ///< Live keypress flakes, at most.
    static constexpr int kMaxColumns = 32;

    struct Flake
    {
        bool active = false;
        float x = 0.0f;         ///< Canvas cells; x is the sway centre.
        float y = 0.0f;
        float vx = 0.0f;        ///< Extra sideways velocity from a puff; decays.
        float vy = 0.0f;
        float fallSpeed = 1.2f; ///< Terminal fall speed, cells per second.
        float swayAmp = 0.5f;
        float swayRate = 0.7f;
        float swayPhase = 0.0f;
        float brightness = 0.8f;
        bool puff = false;      ///< Knocked loose by a keypress.
    };

    struct Sleigh
    {
        bool active = false;
        float x = 0.0f;  ///< Sleigh body, canvas cells. Reindeer run ahead of it.
    };

    Flake* freeFlake();
    void spawnFalling(float width, float y);

    Flake flakes_[kFlakeCount]{};
    float bank_[kMaxColumns]{};  ///< Snow depth per column, in cells.
    Sleigh sleigh_{};
    float spawnTimer_ = 0.0f;
    float sleighTimer_ = 0.0f;
    float width_ = 32.0f;        ///< Last canvas width, for startSleigh().
    bool warmed_ = false;
    unsigned seed_;
};

}  // namespace occam
