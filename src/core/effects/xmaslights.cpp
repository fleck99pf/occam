#include "core/effects/xmaslights.hpp"

#include <algorithm>
#include <cmath>

#include "core/effects/circuit.hpp"
#include "core/effects/util.hpp"

namespace occam {
namespace {

constexpr float kCanvasW = 32.0f;   ///< Bulb layout is fixed to the engine canvas.
constexpr float kCanvasH = 12.0f;
constexpr float kKeyWidth = kCanvasW / 22.0f;   ///< Ornata: 22 columns.
constexpr float kBulbSpacing = 2.0f * kKeyWidth; ///< About every second key.
constexpr float kBulbRadius = 1.0f;
constexpr float kFlareSeconds = 0.5f;
constexpr float kChaseSeconds = 3.0f;
constexpr float kChaseMinWait = 30.0f;
constexpr float kChaseMaxWait = 60.0f;

/// Classic C9 set at full saturation, apart from the warm white -- additive
/// overlap whitens colour, so the coloured bulbs must start as pure as possible.
const Rgb kBulbColours[] = {
    Rgb{255, 20, 10},    // red
    Rgb{20, 255, 40},    // green
    Rgb{30, 60, 255},    // blue
    Rgb{255, 150, 0},    // amber
    Rgb{255, 210, 150},  // warm white
};
constexpr int kColourCount = 5;

const Rgb kWindowGlow{255, 150, 60};

}  // namespace

ChristmasLightsEffect::ChristmasLightsEffect(unsigned seed) : seed_(seed)
{
    // Strands on key rows 0, 2 and 4, staggered half a bulb apart on alternate
    // strands so no two bulbs line up vertically.
    for (int strand = 0; strand < 3; ++strand)
    {
        const float y = circuit::laneCenterY(strand * 2, kCanvasH);
        const float offset = 0.75f + static_cast<float>(strand % 2) * kKeyWidth;
        int index = 0;
        for (float x = offset; x < kCanvasW && bulbCount_ < kMaxBulbs; x += kBulbSpacing)
        {
            Bulb& b = bulbs_[bulbCount_++];
            b.pos = Vec2f{x, y};
            b.strand = strand;
            b.color = kBulbColours[(index + strand * 2) % kColourCount];
            b.twinkleRate = 0.3f + 0.5f * fx::randomUnit(seed_);
            b.twinklePhase = 6.2831853f * fx::randomUnit(seed_);
            ++index;
        }
    }
    chaseTimer_ = kChaseMinWait + (kChaseMaxWait - kChaseMinWait) * fx::randomUnit(seed_);
}

void ChristmasLightsEffect::onInput(const InputEvent& event)
{
    const float kx = event.x * kCanvasW;
    const float ky = event.y * kCanvasH;
    int nearest = -1;
    float best = 1e9f;
    for (int i = 0; i < bulbCount_; ++i)
    {
        const float dx = bulbs_[i].pos.x - kx;
        const float dy = bulbs_[i].pos.y - ky;
        const float d = dx * dx + dy * dy;
        if (d < best)
        {
            best = d;
            nearest = i;
        }
    }
    if (nearest >= 0)
        bulbs_[nearest].flare = 1.0f;
}

void ChristmasLightsEffect::render(Canvas& canvas, float t, float dt)
{
    (void)t;
    dt = std::clamp(dt, 0.0f, 0.1f);
    // Phases wrap rather than accumulate: a raw float time loses precision
    // and freezes the glow after about a week left running.
    breathPhase_ = std::fmod(breathPhase_ + 0.4f * dt, 6.2831853f);
    drift_ = fx::fract(drift_ + 0.01f * dt);

    const int w = static_cast<int>(canvas.width());
    const int h = static_cast<int>(canvas.height());
    const int barRows = std::max(1, static_cast<int>(0.30f * static_cast<float>(h)));

    // A very dark warm room.
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
            canvas.at(static_cast<std::size_t>(x), static_cast<std::size_t>(y)) =
                Texel{0.012f, 0.005f, 0.0f, 1.0f};

    // Window glow for the soundbar: slowly breathing amber, with faint bulb
    // colours drifting across it so it belongs to the same scene.
    const float breath = 0.22f + 0.05f * std::sin(breathPhase_);
    for (int x = 0; x < w; ++x)
    {
        for (int y = 0; y < barRows; ++y)
            fx::addLight(canvas, x, y, kWindowGlow, breath);
        for (int k = 0; k < 3; ++k)
        {
            const float cx = fx::fract(drift_ + static_cast<float>(k) / 3.0f)
                             * static_cast<float>(w);
            const float dx = (static_cast<float>(x) + 0.5f - cx) / 3.0f;
            const float g = 0.08f * std::exp(-0.5f * dx * dx);
            for (int y = 0; y < barRows; ++y)
                fx::addLight(canvas, x, y, kBulbColours[k], g);
        }
    }

    chaseTimer_ -= dt;
    if (chaseStrand_ < 0 && chaseTimer_ <= 0.0f)
    {
        chaseStrand_ = static_cast<int>(fx::nextRandom(seed_) % 3);
        chaseX_ = -3.0f;
        chaseTimer_ = kChaseMinWait + (kChaseMaxWait - kChaseMinWait) * fx::randomUnit(seed_);
    }
    if (chaseStrand_ >= 0)
    {
        chaseX_ += (kCanvasW + 6.0f) / kChaseSeconds * dt;
        if (chaseX_ > kCanvasW + 3.0f)
            chaseStrand_ = -1;
    }

    for (int i = 0; i < bulbCount_; ++i)
    {
        Bulb& b = bulbs_[i];
        b.flare = std::max(0.0f, b.flare - dt / kFlareSeconds);
        b.twinklePhase = std::fmod(b.twinklePhase + b.twinkleRate * dt, 6.2831853f);

        float level = 0.70f + 0.12f * std::sin(b.twinklePhase);
        if (b.strand == chaseStrand_)
        {
            const float dx = (b.pos.x - chaseX_) / 2.5f;
            level += 0.35f * std::exp(-dx * dx);
        }
        level += 0.6f * b.flare;
        fx::addSoftPoint(canvas, b.pos.x, b.pos.y, b.color, std::min(level, 1.3f),
                         kBulbRadius + 0.3f * b.flare);
    }
}

}  // namespace occam

namespace occam {

float ChristmasLightsEffect::maxPhase() const
{
    float m = std::max(breathPhase_, drift_);
    for (int i = 0; i < bulbCount_; ++i)
        m = std::max(m, bulbs_[i].twinklePhase);
    return m;
}

}  // namespace occam
