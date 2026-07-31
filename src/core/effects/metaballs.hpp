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
        r.color = Rgb{240, 210, 255};
        r.radius = 0.16f;
        r.duration = 0.5f;
        r.softness = 2.4f;
        r.blend = BlendMode::Screen;
        return r;
    }
};

}  // namespace occam
