#include "core/effects/fireworks.hpp"

#include <algorithm>
#include <cmath>

#include "core/effects/util.hpp"
#include "core/layout.hpp"

namespace occam {
namespace {

/// A saturated colour at a random hue. Random RGB reads muddy -- picking a hue
/// and keeping saturation high is what makes a shell look like a firework
/// rather than like a dimmed bulb.
///
/// Saturation is near the maximum on purpose. Embers are drawn additively and
/// overlap heavily just after a burst, so any light left in the off-channels
/// accumulates and drags the whole cluster toward white; at 0.72 that happened
/// readily. Leaving those channels near zero is what keeps a red shell red.
Rgb randomShellColor(unsigned& state)
{
    return fromHsv(fx::randomUnit(state), 0.96f, 1.0f);
}

}  // namespace

FireworksEffect::FireworksEffect()
{
    unsigned seed = 0x5BD1E995u;

    // Distance measured the way the grid sees it: dividing by the aspect makes
    // "far apart" mean the same in both axes, since the canvas is far wider
    // than it is tall. Same correction the moon and the burst spray use.
    const auto separation = [this](float ax, float ay, float bx, float by) {
        const float dx = ax - bx;
        const float dy = (ay - by) / aspect_;
        return dx * dx + dy * dy;
    };

    for (int i = 0; i < kStarCount; ++i)
    {
        Star& star = stars_[i];

        // Best-candidate sampling: propose several positions and keep whichever
        // sits furthest from every star already placed.
        //
        // Uniform random placement clusters -- that is what random *is*, not a
        // flaw in the draw -- and at this scale a cluster is not a constellation
        // but a single smear, because neighbouring stars are already within a
        // key of each other. This spreads them without the failure mode of
        // rejection sampling, which can run out of room and place nothing.
        float bestX = fx::randomUnit(seed);
        float bestY = fx::randomUnit(seed);

        if (i > 0)
        {
            float bestScore = -1.0f;
            for (int attempt = 0; attempt < 24; ++attempt)
            {
                const float cx = fx::randomUnit(seed);
                const float cy = fx::randomUnit(seed);

                // The moon counts as an occupant: starlight next to it is
                // washed out anyway, so placing one there wastes a star.
                float nearest = separation(cx, cy, moonX_, moonY_);
                for (int j = 0; j < i; ++j)
                    nearest = std::min(nearest,
                                       separation(cx, cy, stars_[j].x, stars_[j].y));

                if (nearest > bestScore)
                {
                    bestScore = nearest;
                    bestX = cx;
                    bestY = cy;
                }
            }
        }

        star.x = bestX;
        star.y = bestY;

        // A few bright ones among many faint: an evenly-lit field reads as
        // noise, where a range reads as depth.
        const float rank = fx::randomUnit(seed);
        star.brightness = 0.26f + rank * rank * 0.52f;

        // Slow enough to notice only if you look for it. This runs on a work
        // machine; a twinkling keyboard in peripheral vision is the exact
        // distraction the profiles are meant to avoid.
        star.rate = 0.18f + fx::randomUnit(seed) * 0.35f;
        star.phase = fx::randomUnit(seed) * 6.2831853f;

        star.color = fx::randomUnit(seed) < 0.25f ? Rgb{255, 226, 190}
                                                  : Rgb{205, 220, 255};
    }
}

bool FireworksEffect::launchShell(float keyX, float keyY)
{
    Shell* free = nullptr;
    for (Shell& shell : shells_)
    {
        if (!shell.active)
        {
            free = &shell;
            break;
        }
    }
    if (free == nullptr)
        return false;

    const float span = 1.0f - layout::kKeyboardTop;
    const float rel = std::clamp((keyY - layout::kKeyboardTop) / span, 0.0f, 1.0f);

    free->active = true;
    free->x = std::clamp(keyX, 0.03f, 0.97f);
    free->y = launchY_;
    free->burstY = burstHigh_ + rel * (burstLow_ - burstHigh_);

    // Solve for the speed that just reaches the apogee, so a shell decelerates
    // into its burst rather than stopping dead at an arbitrary height.
    const float rise = std::max(0.05f, launchY_ - free->burstY);
    free->vy = -std::sqrt(2.0f * gravity_ * rise);

    free->color = randomShellColor(random_);

    // Roughly one in five is two-tone: core one hue, embers another. Enough
    // variety to notice over a session without every shell being a novelty.
    free->spark = fx::randomUnit(random_) < 0.2f ? randomShellColor(random_)
                                                 : free->color;

    if (flashOnLaunch_)
        addFlash(free->x, free->color, flashGain_ * 0.35f, 0.18f);

    return true;
}

void FireworksEffect::burstShell(const Shell& shell)
{
    const int count = 12 + static_cast<int>(fx::randomUnit(random_) * 8.0f);
    const float spin = fx::randomUnit(random_) * 6.2831853f;
    const float speed = 0.22f + fx::randomUnit(random_) * 0.12f;

    int spawned = 0;
    for (Particle& particle : particles_)
    {
        if (spawned >= count)
            break;
        if (particle.active)
            continue;

        // Even angular spread with jitter: a purely random spread clumps and
        // reads as a splatter rather than a shell.
        const float angle = spin
            + (static_cast<float>(spawned) / static_cast<float>(count))
                  * 6.2831853f
            + (fx::randomUnit(random_) - 0.5f) * 0.35f;
        const float magnitude = speed * (0.55f + fx::randomUnit(random_) * 0.65f);

        particle.active = true;

        // Start spread along the direction of travel rather than all at one
        // point. Coincident embers accumulate additively, and a dozen of them
        // on one cell drive even a fully saturated colour to white -- the pile
        // up at detonation, not the hue, is what made bursts look colourless.
        particle.x = shell.x + std::cos(angle) * 0.020f;
        particle.y = shell.y + std::sin(angle) * 0.020f * aspect_;

        particle.vx = std::cos(angle) * magnitude;

        // Scaled by aspect so the spray is round on the LED grid rather than
        // stretched by the canvas being far wider than it is tall.
        particle.vy = std::sin(angle) * magnitude * aspect_;

        particle.age = 0.0f;
        particle.life = 0.75f + fx::randomUnit(random_) * 0.6f;
        particle.color = fx::randomUnit(random_) < 0.28f ? shell.spark : shell.color;
        ++spawned;
    }

    if (flashOnDetonate_)
        addFlash(shell.x, shell.color, flashGain_, 0.34f);
}

void FireworksEffect::addFlash(float x, Rgb color, float gain, float life)
{
    Flash* target = nullptr;
    for (Flash& flash : flashes_)
    {
        if (!flash.active)
        {
            target = &flash;
            break;
        }
    }

    // Rather than drop a flash when the pool is full, replace the oldest --
    // a detonation the bar ignores is more obviously wrong than one that
    // cuts an earlier flash short.
    if (target == nullptr)
    {
        target = &flashes_[0];
        for (Flash& flash : flashes_)
            if (flash.age > target->age)
                target = &flash;
    }

    target->active = true;
    target->x = x;
    target->age = 0.0f;
    target->life = life;
    target->gain = gain;
    target->color = color;
}

void FireworksEffect::onInput(const InputEvent& event)
{
    lastInput_ = elapsed_;

    if (tokens_ < 1.0f)
        return;
    if (launchShell(event.x, event.y))
        tokens_ -= 1.0f;
}

void FireworksEffect::render(Canvas& canvas, float t, float dt)
{
    elapsed_ = t;
    aspect_ = static_cast<float>(canvas.width())
           / static_cast<float>(canvas.height());
    dt = std::clamp(dt, 0.0f, 0.1f);   // a stall must not teleport the physics

    tokens_ = std::min(tokenCapacity_, tokens_ + tokenRefill_ * dt);

    // Autonomous launches, but only once the keyboard has been quiet for a
    // long while -- see the header for why this is gated on true idleness.
    if (t - lastInput_ > idleLaunchAfter_)
    {
        if (t >= nextAutoLaunch_)
        {
            launchShell(0.12f + fx::randomUnit(random_) * 0.76f,
                        layout::kKeyboardTop
                            + fx::randomUnit(random_) * (1.0f - layout::kKeyboardTop));
            nextAutoLaunch_ = t + idleLaunchMin_
                + fx::randomUnit(random_) * (idleLaunchMax_ - idleLaunchMin_);
        }
    }
    else
    {
        // Keep the timer just ahead of the idle gate, so going quiet does not
        // immediately fire a shell that was scheduled during typing.
        nextAutoLaunch_ = t + idleLaunchMin_;
    }

    for (Shell& shell : shells_)
    {
        if (!shell.active)
            continue;
        shell.vy += gravity_ * dt;
        shell.y += shell.vy * dt;
        if (shell.y <= shell.burstY || shell.vy >= 0.0f)
        {
            burstShell(shell);
            shell.active = false;
        }
    }

    for (Particle& particle : particles_)
    {
        if (!particle.active)
            continue;
        particle.age += dt;
        if (particle.age >= particle.life)
        {
            particle.active = false;
            continue;
        }
        particle.vy += gravity_ * aspect_ * dt;

        // Air drag, so embers slow and hang rather than flying off the edge.
        const float drag = std::max(0.0f, 1.0f - 1.15f * dt);
        particle.vx *= drag;
        particle.vy *= drag;
        particle.x += particle.vx * dt;
        particle.y += particle.vy * dt;
    }

    for (Flash& flash : flashes_)
    {
        if (!flash.active)
            continue;
        flash.age += dt;
        if (flash.age >= flash.life)
            flash.active = false;
    }

    // --- Background -----------------------------------------------------

    const float width = static_cast<float>(canvas.width());
    const float height = static_cast<float>(canvas.height());

    // Clear night. Cloud used to fill this role and has been removed: it is
    // diffuse by construction, so on the keyboard -- the one device that can
    // render something crisp -- it only ever arrived as an even glow. Stars use
    // that crispness instead, and the flat floor keeps every key faintly lit so
    // the board reads as night rather than as switched off.
    canvas.clear(fx::fromRgb(Rgb{6, 8, 18}));

    for (std::size_t py = 0; py < canvas.height(); ++py)
    {
        const float fy = (static_cast<float>(py) + 0.5f) / height;
        for (std::size_t px = 0; px < canvas.width(); ++px)
        {
            const float fxn = (static_cast<float>(px) + 0.5f) / width;

            const float dx = fxn - moonX_;
            const float dy = (fy - moonY_) / aspect_;
            const float d = std::sqrt(dx * dx + dy * dy);
            if (d >= moonRadius_)
                continue;

            const float disc = std::pow(1.0f - d / moonRadius_, 0.55f);
            canvas.at(px, py) = fx::mix(canvas.at(px, py),
                                        fx::fromRgb(Rgb{225, 230, 245}),
                                        std::clamp(disc, 0.0f, 1.0f));
        }
    }

    // Stars go over the sky but under everything else, so a burst drowns them
    // out rather than fighting them.
    //
    // The radius is set by the *keyboard's* grid, not by taste. One key spans
    // roughly 1.45 by 1.3 canvas cells and is point-sampled bilinearly, so a
    // star smaller than that lands between keys and smears into a general
    // brightening with no star visible anywhere -- which is exactly what the
    // first attempt did at radius 0.85.
    for (const Star& star : stars_)
    {
        const float twinkle =
            0.82f + 0.18f * std::sin(t * star.rate + star.phase);

        fx::addSoftPoint(canvas, star.x * width, star.y * height, star.color,
                         star.brightness * twinkle, 1.2f);
    }

    // --- Soundbar's derived flash ---------------------------------------
    //
    // Painted only into y < skyTop_, which no other device samples. Positioned
    // horizontally rather than washing the whole bar: horizontal placement is
    // the one thing the bar can genuinely render, so a burst on the left should
    // bloom on the left.

    for (const Flash& flash : flashes_)
    {
        if (!flash.active)
            continue;
        const float fade = 1.0f - flash.age / flash.life;
        const float intensity = fade * fade * flash.gain;

        for (std::size_t py = 0; py < canvas.height(); ++py)
        {
            const float fy = (static_cast<float>(py) + 0.5f) / height;
            if (fy >= skyTop_)
                break;
            for (std::size_t px = 0; px < canvas.width(); ++px)
            {
                const float fxn = (static_cast<float>(px) + 0.5f) / width;
                const float offset = (fxn - flash.x) / flashWidth_;
                const float falloff = std::exp(-offset * offset);
                fx::addLight(canvas, static_cast<int>(px), static_cast<int>(py),
                             flash.color, intensity * falloff);
            }
        }
    }

    // --- Shells and embers ----------------------------------------------

    for (const Shell& shell : shells_)
    {
        if (!shell.active)
            continue;

        fx::addSoftPoint(canvas, shell.x * width, shell.y * height,
                         Rgb{255, 240, 210}, 1.0f, 1.1f);

        // A short trail behind it, thinning with distance.
        for (int step = 1; step <= 4; ++step)
        {
            const float back = shell.y + static_cast<float>(step) * 0.030f;
            fx::addSoftPoint(canvas, shell.x * width, back * height, shell.color,
                             0.42f / static_cast<float>(step), 0.9f);
        }
    }

    for (const Particle& particle : particles_)
    {
        if (!particle.active)
            continue;

        const float life = 1.0f - particle.age / particle.life;

        // A real shell flashes white at detonation, but only for an instant.
        // Keying that to *normalised* life made it last 62% of the particle's
        // lifetime -- half a second or more, covering the whole bright phase --
        // so every burst read as white whatever colour it actually was. Real
        // time, and only part of the way to white, keeps the flash as an accent
        // on the detonation rather than the thing you see.
        const float flash =
            std::clamp(1.0f - particle.age / 0.07f, 0.0f, 1.0f) * 0.45f;
        const Rgb color{
            static_cast<std::uint8_t>(particle.color.r
                + (255 - particle.color.r) * flash),
            static_cast<std::uint8_t>(particle.color.g
                + (255 - particle.color.g) * flash),
            static_cast<std::uint8_t>(particle.color.b
                + (255 - particle.color.b) * flash)};

        // Held below 1 because embers overlap and `addLight` accumulates: a
        // dozen particles at full intensity clip every channel and the burst
        // goes white again by a different route.
        fx::addSoftPoint(canvas, particle.x * width, particle.y * height, color,
                         life * life * 0.72f, 0.95f);
    }
}

}  // namespace occam
