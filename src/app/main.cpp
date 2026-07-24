#include <cstdio>

#include "occam/version.hpp"

// Phase 0 placeholder. The real entry point (Phase 2) sets up the animation
// engine, the OpenRGB SDK client for keyboard/mouse, and the direct-HID
// Leviathan backend. For now this exists to prove the toolchain builds.
int main()
{
    std::printf("%s %s\n", occam::kProjectName, occam::kVersion);
    return 0;
}
