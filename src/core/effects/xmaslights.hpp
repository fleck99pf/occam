#pragma once

#include "core/effects/effect.hpp"

namespace occam {

/// Classic multicolour strands strung across the keyboard.
///
/// Three strands on alternating key rows, a bulb about every second key, the
/// strands staggered so bulbs never stack into columns. Bulbs glow steadily
/// with a slow, shallow twinkle; once in a while a gentle chase runs along one
/// strand. Never hard blinking -- this is still a work machine.
///
/// The soundbar cannot see the bulbs, which sit in the keyboard's band, so it
/// gets a derived warm "window glow" with faint bulb colours drifting through.
class ChristmasLightsEffect final : public IEffect
{
public:
    struct Vec2f
    {
        float x = 0.0f;
        float y = 0.0f;
    };

    explicit ChristmasLightsEffect(unsigned seed = 0xC9C9C9u);

    const char* name() const override { return "xmaslights"; }
    void render(Canvas& canvas, float t, float dt) override;
    void onInput(const InputEvent& event) override;
    int preferredTickHz() const override { return 30; }
    Rgb accent() const override { return Rgb{230, 40, 40}; }

    Reaction reaction() const override
    {
        Reaction r;
        r.enabled = true;
        r.color = Rgb{255, 190, 110};
        r.radius = 0.09f;
        r.duration = 0.35f;
        r.softness = 1.8f;
        r.blend = BlendMode::Add;
        return r;
    }

    /// Observation for tests. Positions are in canvas cells of a 32x12 canvas.
    int bulbCount() const { return bulbCount_; }
    Vec2f bulbPosition(int i) const { return bulbs_[i].pos; }
    float bulbFlare(int i) const { return bulbs_[i].flare; }
    float maxPhase() const;

private:
    static constexpr int kMaxBulbs = 40;

    struct Bulb
    {
        Vec2f pos;
        int strand = 0;
        Rgb color{255, 255, 255};
        float twinkleRate = 0.5f;
        float twinklePhase = 0.0f;
        float flare = 0.0f;  ///< 1 on a keypress, decaying to 0.
    };

    Bulb bulbs_[kMaxBulbs]{};
    int bulbCount_ = 0;

    float chaseTimer_ = 0.0f;
    float chaseX_ = 0.0f;
    int chaseStrand_ = -1;  ///< -1 when no chase is running.
    float breathPhase_ = 0.0f;  ///< Window-glow breath, radians, wrapped.
    float drift_ = 0.0f;        ///< Bar hue drift, 0..1, wrapped.
    unsigned seed_;
};

}  // namespace occam
