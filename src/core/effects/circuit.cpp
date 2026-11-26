#include "core/effects/circuit.hpp"

#include <algorithm>
#include <cmath>

#include "core/color.hpp"
#include "core/effects/util.hpp"
#include "core/layout.hpp"

namespace occam {

namespace circuit {

float laneCenterY(int lane, float canvasHeight)
{
    const float rows = static_cast<float>(kLaneCount);
    return (layout::kKeyboardTop
            + (static_cast<float>(lane) + 0.5f) / rows * (1.0f - layout::kKeyboardTop))
           * canvasHeight;
}

bool headsCollide(Vec2 a0, Vec2 a1, Vec2 b0, Vec2 b1, float radius)
{
    // Closest approach of the relative motion: b as seen from a. Checking only
    // end positions misses a head-on pair that swaps places inside one tick.
    const float px = b0.x - a0.x;
    const float py = b0.y - a0.y;
    const float vx = (b1.x - b0.x) - (a1.x - a0.x);
    const float vy = (b1.y - b0.y) - (a1.y - a0.y);
    const float vv = vx * vx + vy * vy;
    float s = vv > 1e-9f ? -(px * vx + py * vy) / vv : 0.0f;
    s = std::clamp(s, 0.0f, 1.0f);
    const float dx = px + vx * s;
    const float dy = py + vy * s;
    return dx * dx + dy * dy <= radius * radius;
}

}  // namespace circuit

namespace {

constexpr float kTrailSpacing = 0.5f;   ///< Cells between recorded head positions.
constexpr float kTailLength = 5.0f;     ///< Cells from head to fully faded.
constexpr float kPacketRadius = 0.85f;  ///< Cone radius of each drawn sample.
constexpr float kDyingFade = 0.25f;     ///< Seconds for a collided tail to fade.
constexpr float kSparkLifeMin = 0.30f;
constexpr float kSparkLifeMax = 0.50f;
constexpr float kFlashLife = 0.6f;

}  // namespace

int CircuitEffect::livePackets() const
{
    int n = 0;
    for (const Packet& p : packets_)
        n += p.active ? 1 : 0;
    return n;
}

int CircuitEffect::liveBadPackets() const
{
    int n = 0;
    for (const Packet& p : packets_)
        n += (p.active && p.bad) ? 1 : 0;
    return n;
}

void CircuitEffect::spawn(int w, int h)
{
    Packet* slot = nullptr;
    for (Packet& p : packets_)
    {
        if (!p.active)
        {
            slot = &p;
            break;
        }
    }
    if (slot == nullptr)
        return;

    Packet& p = *slot;
    p = Packet{};
    p.active = true;
    p.bad = liveBadPackets() < kMaxBad && fx::randomUnit(seed_) < 0.2f;

    const float width = static_cast<float>(w);
    const float height = static_cast<float>(h);
    const int lane = static_cast<int>(fx::nextRandom(seed_) % circuit::kLaneCount);
    p.y = circuit::laneCenterY(lane, height);
    p.x = p.bad ? width + 0.5f : -0.5f;

    // Per-packet base speed, tightened from the old 0.25-0.65 widths/s so the
    // slowest packet is no longer sluggish; drift adds overtaking on top.
    p.baseSpeed = (0.30f + 0.25f * fx::randomUnit(seed_)) * width;
    p.driftPhase = 6.2831853f * fx::randomUnit(seed_);
    p.driftRate = 0.5f + 0.7f * fx::randomUnit(seed_);

    // Good packets vary within a teal-to-green family; bad ones are red to
    // red-orange. Saturation stays high because additive overlap whitens.
    if (p.bad)
        p.color = fromHsv(0.97f + 0.08f * fx::randomUnit(seed_), 0.92f, 1.0f);
    else
        p.color = fromHsv(0.40f + 0.15f * fx::randomUnit(seed_),
                          0.85f + 0.10f * fx::randomUnit(seed_), 1.0f);

    // One optional turn, decided at spawn: somewhere in the middle 70% of the
    // run, to any other lane.
    if (fx::randomUnit(seed_) < 0.4f)
    {
        int target = static_cast<int>(fx::nextRandom(seed_) % (circuit::kLaneCount - 1));
        if (target >= lane)
            ++target;
        p.targetY = circuit::laneCenterY(target, height);
        const float along = 0.15f + 0.70f * fx::randomUnit(seed_);
        p.turnX = p.bad ? width * (1.0f - along) : width * along;
        p.phase = Phase::Run;
    }
    else
    {
        p.phase = Phase::After;
    }

    p.trail[0] = circuit::Vec2{p.x, p.y};
    p.trailHead = 0;
    p.trailCount = 1;
}

void CircuitEffect::advance(Packet& p, float distance)
{
    const float dir = p.bad ? -1.0f : 1.0f;

    // At most three legs in one tick: run to the corner, turn, carry on. The
    // leftover distance passes from leg to leg so a turn costs no time.
    for (int leg = 0; leg < 3 && distance > 0.0f; ++leg)
    {
        if (p.phase == Phase::Turning)
        {
            const float gap = p.targetY - p.y;
            const float step = std::min(distance, std::fabs(gap));
            p.y += gap > 0.0f ? step : -step;
            distance -= step;
            if (std::fabs(p.targetY - p.y) < 1e-4f)
            {
                p.y = p.targetY;
                p.phase = Phase::After;
            }
        }
        else if (p.phase == Phase::Run)
        {
            const float gap = (p.turnX - p.x) * dir;
            if (gap <= distance)
            {
                p.x = p.turnX;
                distance -= std::max(0.0f, gap);
                p.phase = Phase::Turning;
            }
            else
            {
                p.x += distance * dir;
                distance = 0.0f;
            }
        }
        else
        {
            p.x += distance * dir;
            distance = 0.0f;
        }
    }

    // Record the path. A large jump records only its endpoint, which is fine:
    // the head has left the screen or the tail simply straightens.
    const circuit::Vec2& last = p.trail[p.trailHead];
    const float dx = p.x - last.x;
    const float dy = p.y - last.y;
    if (dx * dx + dy * dy >= kTrailSpacing * kTrailSpacing)
    {
        p.trailHead = (p.trailHead + 1) % kTrailSamples;
        p.trail[p.trailHead] = circuit::Vec2{p.x, p.y};
        p.trailCount = std::min(p.trailCount + 1, kTrailSamples);
    }
}

void CircuitEffect::collide(Packet& a, Packet& b)
{
    ++collisions_;
    a.dying = true;
    b.dying = true;

    const float cx = (a.x + b.x) * 0.5f;
    const float cy = (a.y + b.y) * 0.5f;

    // Sparks in both colours rather than one averaged colour: an average of
    // teal and red is grey, and they mix by addition only where they overlap.
    const int count = 6 + static_cast<int>(fx::nextRandom(seed_) % 5);
    int emitted = 0;
    for (Spark& s : sparks_)
    {
        if (emitted >= count)
            break;
        if (s.active)
            continue;
        const float angle = 6.2831853f * fx::randomUnit(seed_);
        const float speed = 3.0f + 4.0f * fx::randomUnit(seed_);
        s.active = true;
        s.x = cx;
        s.y = cy;
        s.vx = std::cos(angle) * speed;
        s.vy = std::sin(angle) * speed;
        s.age = 0.0f;
        s.life = kSparkLifeMin + (kSparkLifeMax - kSparkLifeMin) * fx::randomUnit(seed_);
        s.color = (emitted % 2 == 0) ? a.color : b.color;
        ++emitted;
    }

    for (Flash& f : flashes_)
    {
        if (f.active)
            continue;
        f.active = true;
        f.x = cx;
        f.age = 0.0f;
        f.color = Rgb{static_cast<std::uint8_t>((a.color.r + b.color.r) / 2),
                      static_cast<std::uint8_t>((a.color.g + b.color.g) / 2),
                      static_cast<std::uint8_t>((a.color.b + b.color.b) / 2)};
        break;
    }
}

void CircuitEffect::drawPacket(Canvas& canvas, const Packet& p) const
{
    const int w = static_cast<int>(canvas.width());
    const int h = static_cast<int>(canvas.height());

    // Max-blend the head and trail into a scratch field first, then add it
    // once. Adding each overlapping sample directly would stack light and
    // whiten the packet long before it looked brighter.
    float field[32 * 12];
    if (w * h > static_cast<int>(sizeof(field) / sizeof(field[0])))
        return;
    std::fill(field, field + w * h, 0.0f);

    auto stamp = [&](float px, float py, float weight) {
        if (weight <= 0.0f)
            return;
        const int x0 = std::max(0, static_cast<int>(std::floor(px - kPacketRadius)));
        const int x1 = std::min(w - 1, static_cast<int>(std::ceil(px + kPacketRadius)));
        const int y0 = std::max(0, static_cast<int>(std::floor(py - kPacketRadius)));
        const int y1 = std::min(h - 1, static_cast<int>(std::ceil(py + kPacketRadius)));
        for (int y = y0; y <= y1; ++y)
            for (int x = x0; x <= x1; ++x)
            {
                const float dx = static_cast<float>(x) + 0.5f - px;
                const float dy = static_cast<float>(y) + 0.5f - py;
                const float d = std::sqrt(dx * dx + dy * dy);
                const float v = weight * std::max(0.0f, 1.0f - d / kPacketRadius);
                float& cell = field[y * w + x];
                cell = std::max(cell, v);
            }
    };

    // A dying packet has no head; its tail just fades in place.
    float along = 0.0f;
    float prevX = p.x;
    float prevY = p.y;
    if (!p.dying)
        stamp(p.x, p.y, 1.0f);
    for (int i = 0; i < p.trailCount; ++i)
    {
        const circuit::Vec2& s =
            p.trail[(p.trailHead - i + kTrailSamples) % kTrailSamples];
        along += std::sqrt((s.x - prevX) * (s.x - prevX) + (s.y - prevY) * (s.y - prevY));
        prevX = s.x;
        prevY = s.y;
        if (along >= kTailLength)
            break;
        stamp(s.x, s.y, 1.0f - along / kTailLength);
    }

    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
            fx::addLight(canvas, x, y, p.color, field[y * w + x] * p.fade);
}

void CircuitEffect::render(Canvas& canvas, float t, float dt)
{
    (void)t;

    // A stalled frame should not fling packets across the board in one step.
    dt = std::clamp(dt, 0.0f, 0.1f);

    const int w = static_cast<int>(canvas.width());
    const int h = static_cast<int>(canvas.height());
    const float width = static_cast<float>(w);

    // Static base, identical every frame. Keeping it still is what makes this
    // profile calm: all the motion belongs to the packets.
    for (int y = 0; y < h; ++y)
    {
        for (int x = 0; x < w; ++x)
        {
            const float n = fx::hashNoise(x, y, 7);
            const float level = n > 0.82f ? 0.26f : (n > 0.72f ? 0.13f : 0.045f);
            canvas.at(static_cast<std::size_t>(x), static_cast<std::size_t>(y)) =
                Texel{level * 0.10f, level, level * 0.92f, 1.0f};
        }
    }

    spawnTimer_ -= dt;
    if (spawnTimer_ <= 0.0f)
    {
        spawnTimer_ = 0.4f + 1.4f * fx::randomUnit(seed_);
        spawn(w, h);
    }

    // Move every packet, remembering where each head started so collisions can
    // be judged over the whole tick rather than at its end.
    circuit::Vec2 start[kPacketCount];
    for (int i = 0; i < kPacketCount; ++i)
    {
        Packet& p = packets_[i];
        start[i] = circuit::Vec2{p.x, p.y};
        if (!p.active)
            continue;

        if (p.dying)
        {
            p.fade -= dt / kDyingFade;
            if (p.fade <= 0.0f)
                p.active = false;
            continue;
        }

        p.driftPhase += p.driftRate * dt;
        const float speed = p.baseSpeed * (1.0f + 0.15f * std::sin(p.driftPhase));
        advance(p, speed * dt);

        // Gone once the whole tail is off the board.
        if (p.x < -kTailLength - 1.0f || p.x > width + kTailLength + 1.0f)
            p.active = false;
    }

    for (int i = 0; i < kPacketCount; ++i)
    {
        Packet& a = packets_[i];
        if (!a.active || a.dying || a.bad)
            continue;
        for (int j = 0; j < kPacketCount; ++j)
        {
            Packet& b = packets_[j];
            if (!b.active || b.dying || !b.bad)
                continue;
            if (circuit::headsCollide(start[i], circuit::Vec2{a.x, a.y},
                                      start[j], circuit::Vec2{b.x, b.y}))
            {
                collide(a, b);
                break;
            }
        }
    }

    for (const Packet& p : packets_)
        if (p.active)
            drawPacket(canvas, p);

    for (Spark& s : sparks_)
    {
        if (!s.active)
            continue;
        s.age += dt;
        if (s.age >= s.life)
        {
            s.active = false;
            continue;
        }
        const float drag = std::max(0.0f, 1.0f - 4.0f * dt);
        s.vx *= drag;
        s.vy *= drag;
        s.x += s.vx * dt;
        s.y += s.vy * dt;
        fx::addSoftPoint(canvas, s.x, s.y, s.color, 0.8f * (1.0f - s.age / s.life), 0.8f);
    }

    // The bar strip: rows above 0.30 of the canvas, which the keyboard (from
    // 0.35) never samples. A broad, dim horizontal glow at the collision column.
    const int barRows = std::max(1, static_cast<int>(0.30f * static_cast<float>(h)));
    for (Flash& f : flashes_)
    {
        if (!f.active)
            continue;
        f.age += dt;
        if (f.age >= kFlashLife)
        {
            f.active = false;
            continue;
        }
        const float strength = 0.35f * (1.0f - f.age / kFlashLife);
        for (int x = 0; x < w; ++x)
        {
            const float dx = (static_cast<float>(x) + 0.5f - f.x) / 2.5f;
            const float g = strength * std::exp(-0.5f * dx * dx);
            for (int y = 0; y < barRows; ++y)
                fx::addLight(canvas, x, y, f.color, g);
        }
    }
}

}  // namespace occam
