#pragma once

#include "core/effects/effect.hpp"

namespace occam {

/// Two or three blobs drifting and merging, lava-lamp fashion.
class MetaballsEffect final : public IEffect
{
public:
    const char* name() const override { return "metaballs"; }
    void render(Canvas& canvas, float t, float dt) override;
    int preferredTickHz() const override { return 40; }
    Rgb accent() const override { return Rgb{165, 75, 245}; }

    Reaction reaction() const override
    {
        Reaction r;
        r.enabled = true;
        // Cyan-white against a violet-to-magenta field, so the flash separates
        // by hue and not only by brightness. Screening a near-white over an
        // already-bright blob is close to a no-op, which is why this used to
        // vanish precisely when it landed somewhere interesting; Add pushes
        // past the surface instead.
        r.color = Rgb{170, 240, 255};
        r.radius = 0.30f;
        r.duration = 0.75f;
        r.softness = 1.6f;
        r.blend = BlendMode::Add;
        return r;
    }
};

}  // namespace occam
