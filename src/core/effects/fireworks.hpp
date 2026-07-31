#pragma once

#include "core/effects/effect.hpp"

namespace occam {

/// Starfield with a fixed moon; keypresses launch shells that burst over it.
///
/// The whole canvas is sky rather than sky-over-ground. Shells rise from below
/// the bottom edge, so "the ground" is off-camera and every device shows only
/// the part of the scene it can actually render:
///
///   - The keyboard is the crisp window: the stars and the bursts themselves.
///   - The soundbar samples y 0..0.55, so it owns the moon outright -- but a
///     burst below 0.55 is invisible to it and one above is averaged down to
///     almost nothing. It therefore gets a *derived* flash painted into
///     y < 0.35, which nothing else samples (CLAUDE.md: devices without a
///     matrix take a derived signal, not a downsample).
///   - The mouse sees the lower right of the field, so the sky floor gives it a
///     resting tint and nearby bursts light it.
///
/// Drifting cloud filled the idle state first and was removed. Cloud is diffuse
/// by construction, so on the keyboard -- the one device here that can render
/// anything crisp -- it only ever arrived as an even glow, spending that
/// device's single advantage on the thing it is worst at. Stars use it instead.
class FireworksEffect final : public IEffect
{
public:
    FireworksEffect();

    const char* name() const override { return "fireworks"; }
    void render(Canvas& canvas, float t, float dt) override;
    void onInput(const InputEvent& event) override;

    Rgb accent() const override { return Rgb{245, 185, 60}; }

    /// Every key gets an ember, whether or not it earned a shell.
    ///
    /// Rate limiting means most keypresses launch nothing, and a keyboard that
    /// answers only one press in four reads as broken. This is deliberately
    /// small and warm: on the keys that *do* launch, it lands first and marks
    /// where the shell is headed.
    Reaction reaction() const override
    {
        Reaction r;
        r.enabled = true;
        r.color = Rgb{255, 200, 110};
        r.radius = 0.11f;
        r.duration = 0.35f;
        r.softness = 1.8f;
        r.blend = BlendMode::Add;
        return r;
    }

private:
    /// A rising shell. Bursts on reaching its apogee.
    struct Shell
    {
        bool active = false;
        float x = 0.0f;
        float y = 0.0f;
        float vy = 0.0f;
        float burstY = 0.0f;
        Rgb color{255, 255, 255};
        Rgb spark{255, 255, 255};
    };

    /// One ember of a burst.
    struct Particle
    {
        bool active = false;
        float x = 0.0f;
        float y = 0.0f;
        float vx = 0.0f;
        float vy = 0.0f;
        float age = 0.0f;
        float life = 1.0f;
        Rgb color{255, 255, 255};
    };

    /// A fixed point of starlight.
    ///
    /// The keyboard is the only device that can render something small and
    /// crisp, so this is what it gets: many dim points rather than one bright
    /// object. Two constraints shape them, both from the hardware rather than
    /// from taste -- a star must be at least a key wide or bilinear sampling
    /// smears it into a general brightening, and stars must be held apart or
    /// neighbours merge into a single blob at this density.
    struct Star
    {
        float x = 0.0f;
        float y = 0.0f;
        float brightness = 0.0f;
        float rate = 0.0f;    ///< Twinkle speed, deliberately slow.
        float phase = 0.0f;
        Rgb color{255, 255, 255};
    };

    /// A flash painted into the soundbar's private strip of canvas.
    struct Flash
    {
        bool active = false;
        float x = 0.0f;
        float age = 0.0f;
        float life = 0.3f;
        float gain = 1.0f;
        Rgb color{255, 255, 255};
    };

    /// Returns false when the shell pool is full, so the caller can decline to
    /// spend a token on a launch that never happened.
    bool launchShell(float keyX, float keyY);

    void burstShell(const Shell& shell);
    void addFlash(float x, Rgb color, float gain, float life);

    // Fixed pools: the animation hot path must not allocate (CLAUDE.md).
    static constexpr int kMaxShells = 5;
    static constexpr int kMaxParticles = 120;
    static constexpr int kMaxFlashes = 6;
    static constexpr int kStarCount = 18;

    Shell shells_[kMaxShells]{};
    Particle particles_[kMaxParticles]{};
    Flash flashes_[kMaxFlashes]{};

    /// Fixed at construction, not per frame: a sky whose stars reshuffle is a
    /// sky nobody believes, and the same reasoning keeps the circuit traces
    /// identical between runs.
    Star stars_[kStarCount]{};

    unsigned random_ = 0x9E3779B9u;

    /// Canvas width over height, refreshed each frame rather than hardcoded.
    /// Bursts and the moon are shaped in cell space so they stay round on the
    /// LED grid, which needs the real proportions of whatever canvas we get.
    float aspect_ = 32.0f / 12.0f;

    float elapsed_ = 0.0f;
    float lastInput_ = -1000.0f;
    float nextAutoLaunch_ = 0.0f;

    /// Token bucket. A fixed cooldown reads as a metronome; a bucket lets a
    /// typed word throw two or three shells and then fall quiet, which is how
    /// real displays behave -- in volleys.
    float tokens_ = 3.0f;
    float tokenCapacity_ = 3.0f;
    float tokenRefill_ = 1.0f / 0.7f;   ///< Tokens per second.

    // --- Tunables -------------------------------------------------------

    /// Burst height range, top of keyboard band to well below it. Deliberately
    /// compressed rather than mapping key row straight to height: a bottom-row
    /// key bursting at its own height would have no visible rise at all. The
    /// column carries the "my key did that" association -- it is exact and
    /// untouched -- so compressing height costs almost nothing.
    float burstHigh_ = 0.40f;
    float burstLow_ = 0.74f;

    /// Just off the bottom edge, so even the nearest row gets a trail.
    float launchY_ = 1.03f;

    float gravity_ = 0.55f;

    /// The soundbar's exaggerated response. Detonation is the interesting one;
    /// a launch flash is available but off by default, since it fires on every
    /// shell and risks turning the bar into a strobe.
    bool flashOnDetonate_ = true;
    bool flashOnLaunch_ = false;
    float flashGain_ = 1.0f;
    float flashWidth_ = 0.20f;

    /// Sky strip nothing but the soundbar samples. Kept clear of the keyboard's
    /// top edge at 0.35 so bilinear sampling cannot bleed the flash into it.
    float skyTop_ = 0.32f;

    /// Sits in the sky strip, clear of the keyboard entirely -- it belongs to
    /// the soundbar, where a fixed bright point at one column is exactly what a
    /// diffuse horizontal wash can render. On the keyboard it was simply the
    /// brightest thing on the board at all times, competing with the bursts.
    ///
    /// The size is bounded by that choice rather than chosen freely: the disc
    /// is round in cell space, so it stands `moonRadius_ * aspect` tall, and
    /// the sky is only 0.35 of the canvas. Much larger and it reaches back down
    /// into the keyboard's top row.
    float moonX_ = 0.72f;
    float moonY_ = 0.16f;
    float moonRadius_ = 0.06f;

    /// Autonomous launches, but only once the keyboard is genuinely idle --
    /// not merely between keystrokes. Fireworks going off while you are
    /// reading would be the distraction this profile is meant to avoid.
    float idleLaunchAfter_ = 60.0f;
    float idleLaunchMin_ = 20.0f;
    float idleLaunchMax_ = 40.0f;
};

}  // namespace occam
