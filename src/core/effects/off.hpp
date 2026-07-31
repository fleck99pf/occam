#pragma once

#include "core/effects/effect.hpp"

namespace occam {

/// Every LED black. Not a hand-back to the device's own effect, which would
/// leave it spectrum-cycling; the point is to hold it dark.
class OffEffect final : public IEffect
{
public:
    const char* name() const override { return "off"; }
    void render(Canvas& canvas, float t, float dt) override;
    bool isAnimated() const override { return false; }
    Rgb accent() const override { return Rgb{68, 68, 74}; }
};

}  // namespace occam
