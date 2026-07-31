#pragma once

#include <functional>
#include <memory>
#include <vector>

#include "core/effects/all.hpp"

namespace occam {

/// A selectable profile: a display name and the effect it activates.
///
/// Effects are code, profiles are data (CLAUDE.md, Phase 2 design). This list
/// is the code half; palettes and parameters move into config as the remaining
/// effects land.
struct Profile
{
    const char* id;
    const char* label;
    std::function<std::unique_ptr<IEffect>()> create;
};

/// The profiles the tray menu offers, in menu order.
const std::vector<Profile>& profiles();

/// Index of a profile by id, or 0 if it is not known.
std::size_t profileIndex(const char* id);

}  // namespace occam
