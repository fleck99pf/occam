#pragma once

#include "core/effects/effect.hpp"

namespace occam {

/// Geometry for Circuit's packets, separate from the effect so it can be tested.
namespace circuit {

/// One lane per keyboard row. The keyboard is the only device that can show a
/// packet crisply, so lanes follow its rows rather than the canvas's.
inline constexpr int kLaneCount = 6;

/// Lane centre in canvas cells.
float laneCenterY(int lane, float canvasHeight);

struct Vec2
{
    float x = 0.0f;
    float y = 0.0f;
};

/// Whether two heads, each moving linearly from *0 to *1 over one tick, came
/// within `radius` cells of each other at any moment of it.
bool headsCollide(Vec2 a0, Vec2 a1, Vec2 b0, Vec2 b1, float radius = 0.6f);

}  // namespace circuit

/// Dim static traces with packets running along them.
///
/// The base pattern never moves, which is what keeps it calm; all the motion is
/// a handful of packets travelling lanes that sit on the keyboard's rows. Good
/// packets run left to right in a teal-to-green band; the occasional red "bad"
/// packet runs right to left, and when the two meet head-on both end in a small
/// spray of sparks in each other's colours.
///
/// Lanes follow key rows rather than canvas rows on purpose. The old pulses ran
/// on single canvas rows, a third of which lie above the keyboard's band --
/// invisible except as a faint wash on the soundbar -- and the rest straddled
/// two key rows and blurred across both.
class CircuitEffect final : public IEffect
{
public:
    explicit CircuitEffect(unsigned seed = 0x9E3779B9u) : seed_(seed) {}

    const char* name() const override { return "circuit"; }
    void render(Canvas& canvas, float t, float dt) override;
    int preferredTickHz() const override { return 30; }
    Rgb accent() const override { return Rgb{0, 200, 140}; }

    Reaction reaction() const override
    {
        Reaction r;
        r.enabled = true;
        // Reads as a node on the board briefly energising. The base is almost
        // black, so Add carries it -- the old settings were understated less
        // because of the colour than the geometry: radius 0.12 with a squared
        // falloff lights barely a key and a half.
        r.color = Rgb{160, 255, 245};
        r.radius = 0.24f;
        r.duration = 0.70f;
        r.softness = 1.5f;
        r.blend = BlendMode::Add;
        return r;
    }

    /// Observation for tests.
    int livePackets() const;
    int liveBadPackets() const;
    int collisions() const { return collisions_; }

private:
    static constexpr int kPacketCount = 8;
    static constexpr int kMaxBad = 2;
    static constexpr int kTrailSamples = 12;
    static constexpr int kSparkCount = 32;
    static constexpr int kFlashCount = 4;

    enum class Phase
    {
        Run,      ///< On its lane, before any turn.
        Turning,  ///< Moving vertically towards its target lane.
        After,    ///< On its new lane, or never turning.
    };

    struct Packet
    {
        bool active = false;
        bool bad = false;     ///< Travels right to left.
        bool dying = false;   ///< Collided: head gone, tail fading.
        float fade = 1.0f;
        float x = 0.0f;       ///< Head, canvas cells.
        float y = 0.0f;
        float targetY = 0.0f;
        float turnX = 0.0f;
        Phase phase = Phase::After;
        float baseSpeed = 10.0f;  ///< Cells per second.
        float driftPhase = 0.0f;
        float driftRate = 1.0f;
        Rgb color{0, 255, 200};

        /// Recent head positions, newest at trailHead, spaced ~0.5 cells, so
        /// the tail follows the path the head actually took -- around a turn.
        circuit::Vec2 trail[kTrailSamples]{};
        int trailHead = 0;
        int trailCount = 0;
    };

    struct Spark
    {
        bool active = false;
        float x = 0.0f;
        float y = 0.0f;
        float vx = 0.0f;
        float vy = 0.0f;
        float age = 0.0f;
        float life = 0.4f;
        Rgb color{255, 255, 255};
    };

    /// Derived soundbar flash: the bar cannot see a collision on the keyboard,
    /// so it gets its own dim glow at the collision's column.
    struct Flash
    {
        bool active = false;
        float x = 0.0f;
        float age = 0.0f;
        Rgb color{255, 255, 255};
    };

    void spawn(int w, int h);
    void advance(Packet& p, float distance);
    void collide(Packet& a, Packet& b);
    void drawPacket(Canvas& canvas, const Packet& p) const;

    Packet packets_[kPacketCount]{};
    Spark sparks_[kSparkCount]{};
    Flash flashes_[kFlashCount]{};
    float spawnTimer_ = 0.0f;
    int collisions_ = 0;
    unsigned seed_;
};

}  // namespace occam
