#include "core/effects/snowfall.hpp"

#include <algorithm>
#include <cmath>

#include "core/effects/circuit.hpp"
#include "core/effects/util.hpp"

namespace occam {
namespace {

constexpr float kSpawnInterval = 0.65f;  ///< Mean seconds between new flakes.
constexpr float kFlakeRadius = 1.0f;     ///< Soft-point radius: ~2 cells across.
constexpr float kGravity = 3.0f;         ///< Cells/s^2, for puffed flakes only.
constexpr float kDeposit = 0.06f;        ///< Depth one landing flake adds.
constexpr float kMeltRate = 0.0072f;     ///< Fraction of depth lost per second.
constexpr float kBankCap = 1.3f;         ///< About one key row.
constexpr float kSleighSeconds = 7.0f;
constexpr float kSleighMargin = 6.0f;    ///< Cells off-board at each end.
constexpr float kSleighMinWait = 120.0f;
constexpr float kSleighMaxWait = 180.0f;
constexpr float kSleighFirstWait = 3.0f;  ///< Shortly after the mode starts.

const Rgb kFlakeColour{235, 242, 255};
const Rgb kBankColour{200, 215, 235};
const Rgb kMoonColour{150, 180, 230};
const Rgb kSleighColour{255, 190, 90};
const Rgb kReindeerColour{180, 120, 60};
const Rgb kRudolphColour{255, 40, 30};
const Rgb kSparkleColour{255, 220, 140};

}  // namespace

SnowfallEffect::SnowfallEffect(unsigned seed) : seed_(seed)
{
    sleighTimer_ = kSleighFirstWait;
}

int SnowfallEffect::liveFlakes() const
{
    int n = 0;
    for (const Flake& f : flakes_)
        n += f.active ? 1 : 0;
    return n;
}

int SnowfallEffect::livePuffFlakes() const
{
    int n = 0;
    for (const Flake& f : flakes_)
        n += (f.active && f.puff) ? 1 : 0;
    return n;
}

float SnowfallEffect::maxBankDepth() const
{
    return *std::max_element(bank_, bank_ + kMaxColumns);
}

void SnowfallEffect::startSleigh()
{
    sleigh_.active = true;
    sleigh_.x = -kSleighMargin;
}

SnowfallEffect::Flake* SnowfallEffect::freeFlake()
{
    for (Flake& f : flakes_)
        if (!f.active)
            return &f;
    return nullptr;
}

void SnowfallEffect::spawnFalling(float width, float y)
{
    Flake* f = freeFlake();
    if (f == nullptr)
        return;
    *f = Flake{};
    f->active = true;
    f->x = width * fx::randomUnit(seed_);
    f->y = y;
    f->fallSpeed = 0.9f + 0.9f * fx::randomUnit(seed_);
    f->vy = f->fallSpeed;
    f->swayAmp = 0.3f + 0.5f * fx::randomUnit(seed_);
    f->swayRate = 0.4f + 0.6f * fx::randomUnit(seed_);
    f->swayPhase = 6.2831853f * fx::randomUnit(seed_);
    f->brightness = 0.55f + 0.35f * fx::randomUnit(seed_);
}

void SnowfallEffect::onInput(const InputEvent& event)
{
    // A keypress knocks a little snow loose from the key: a few flakes thrown
    // up and out, which then fall like any other. Dropped if the pool is full.
    const float kx = event.x * width_;
    const float ky = event.y * 12.0f;
    //
    // Capped: at an ordinary typing pace uncapped puffs filled the whole pool,
    // starving the falling snow and washing the keyboard out to white.
    const int room = kMaxPuffs - livePuffFlakes();
    const int count = std::min(room, 3 + static_cast<int>(fx::nextRandom(seed_) % 3));
    for (int i = 0; i < count; ++i)
    {
        Flake* f = freeFlake();
        if (f == nullptr)
            return;
        *f = Flake{};
        f->active = true;
        f->x = kx;
        f->y = ky;
        f->vx = (fx::randomUnit(seed_) - 0.5f) * 3.0f;
        f->vy = -(2.0f + 1.5f * fx::randomUnit(seed_));
        f->fallSpeed = 0.9f + 0.9f * fx::randomUnit(seed_);
        f->swayAmp = 0.2f + 0.3f * fx::randomUnit(seed_);
        f->swayRate = 0.4f + 0.6f * fx::randomUnit(seed_);
        f->swayPhase = 6.2831853f * fx::randomUnit(seed_);
        f->brightness = 0.7f + 0.25f * fx::randomUnit(seed_);
        f->puff = true;
    }
}

void SnowfallEffect::render(Canvas& canvas, float t, float dt)
{
    dt = std::clamp(dt, 0.0f, 0.1f);

    const int w = std::min(static_cast<int>(canvas.width()), kMaxColumns);
    const int h = static_cast<int>(canvas.height());
    const float width = static_cast<float>(w);
    const float height = static_cast<float>(h);
    width_ = width;

    // Start mid-snowfall rather than on an empty sky.
    if (!warmed_)
    {
        warmed_ = true;
        for (int i = 0; i < 14; ++i)
            spawnFalling(width, height * fx::randomUnit(seed_));
    }

    // Sky: very dim deep blue, with cold moonlight in the soundbar's strip
    // (rows above 0.30 of the canvas, which the keyboard never samples).
    const int barRows = std::max(1, static_cast<int>(0.30f * height));
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < static_cast<int>(canvas.width()); ++x)
            canvas.at(static_cast<std::size_t>(x), static_cast<std::size_t>(y)) =
                Texel{0.0f, 0.008f, 0.035f, 1.0f};
    for (int x = 0; x < w; ++x)
    {
        const float moon = 0.16f + 0.06f * std::sin(static_cast<float>(x) * 0.3f + t * 0.05f);
        for (int y = 0; y < barRows; ++y)
            fx::addLight(canvas, x, y, kMoonColour, moon);
    }

    spawnTimer_ -= dt;
    if (spawnTimer_ <= 0.0f)
    {
        spawnTimer_ = kSpawnInterval * (0.5f + fx::randomUnit(seed_));
        spawnFalling(width, -1.0f);
    }

    // Melt in proportion to depth, so the bank settles instead of filling up.
    for (int x = 0; x < w; ++x)
        bank_[x] = std::max(0.0f, bank_[x] - bank_[x] * kMeltRate * dt);

    for (Flake& f : flakes_)
    {
        if (!f.active)
            continue;
        f.vy = std::min(f.fallSpeed, f.vy + kGravity * dt);
        f.vx *= std::max(0.0f, 1.0f - 2.0f * dt);
        f.x += f.vx * dt;
        f.y += f.vy * dt;
        f.swayPhase += f.swayRate * dt;

        const float drawX = f.x + f.swayAmp * std::sin(f.swayPhase);
        const int col = std::clamp(static_cast<int>(drawX), 0, w - 1);

        // Landing: the flake joins the bank, spreading a little to neighbours
        // so the bank grows as a drift rather than a row of spikes.
        if (f.vy > 0.0f && f.y >= height - bank_[col] - 0.3f)
        {
            bank_[col] = std::min(kBankCap, bank_[col] + kDeposit);
            if (col > 0)
                bank_[col - 1] = std::min(kBankCap, bank_[col - 1] + kDeposit * 0.5f);
            if (col < w - 1)
                bank_[col + 1] = std::min(kBankCap, bank_[col + 1] + kDeposit * 0.5f);
            f.active = false;
            continue;
        }
        if (drawX < -2.0f || drawX > width + 2.0f)
        {
            f.active = false;
            continue;
        }
        fx::addSoftPoint(canvas, drawX, f.y, kFlakeColour, f.brightness, kFlakeRadius);
    }

    // The bank: a soft glow filling each column from the bottom edge up.
    for (int x = 0; x < w; ++x)
        for (int y = h - 2; y < h; ++y)
        {
            const float cover = fx::spanCoverage(y, height - bank_[x], height);
            fx::addLight(canvas, x, y, kBankColour, 0.55f * cover);
        }

    sleighTimer_ -= dt;
    if (sleighTimer_ <= 0.0f)
    {
        sleighTimer_ = kSleighMinWait + (kSleighMaxWait - kSleighMinWait) * fx::randomUnit(seed_);
        if (!sleigh_.active)
            startSleigh();
    }

    if (sleigh_.active)
    {
        sleigh_.x += (width + 2.0f * kSleighMargin) / kSleighSeconds * dt;
        if (sleigh_.x > width + kSleighMargin)
        {
            sleigh_.active = false;
        }
        else
        {
            // Along the keyboard's top row. Dots 1.6 cells apart, so each
            // reads as its own key rather than merging into a bar.
            const float y = circuit::laneCenterY(0, height);
            fx::addSoftPoint(canvas, sleigh_.x, y, kSleighColour, 1.0f, 1.0f);
            for (int k = 1; k <= 3; ++k)
                fx::addSoftPoint(canvas, sleigh_.x + 1.6f * static_cast<float>(k), y,
                                 k == 3 ? kRudolphColour : kReindeerColour,
                                 k == 3 ? 0.9f : 0.6f, 0.9f);
            for (int k = 1; k <= 3; ++k)
            {
                const float flicker = 0.5f + 0.5f * fx::randomUnit(seed_);
                fx::addSoftPoint(canvas, sleigh_.x - 1.5f * static_cast<float>(k), y,
                                 kSparkleColour,
                                 flicker * 0.5f * (1.0f - 0.25f * static_cast<float>(k)), 0.7f);
            }

            // Derived soundbar streak at the sleigh's column.
            for (int x = 0; x < w; ++x)
            {
                const float dx = (static_cast<float>(x) + 0.5f - sleigh_.x) / 2.0f;
                const float g = 0.35f * std::exp(-0.5f * dx * dx);
                for (int yy = 0; yy < barRows; ++yy)
                    fx::addLight(canvas, x, yy, kSleighColour, g);
            }
        }
    }
}

}  // namespace occam
