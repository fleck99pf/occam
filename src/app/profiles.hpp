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
/// Which tray submenu a profile lives in. `None` sits at the top level.
enum class Category
{
    None,
    Tech,
    Organic,
    Seasonal,
};

/// Submenu label for a category; empty for `None`.
const char* categoryLabel(Category category);

struct Profile
{
    const char* id;
    const char* label;
    Category category;
    std::function<std::unique_ptr<IEffect>()> create;
};

/// The profiles the tray menu offers, in menu order.
const std::vector<Profile>& profiles();

/// Index of a profile by id, or 0 if it is not known.
std::size_t profileIndex(const char* id);

/// Whether an id names a real profile. profileIndex cannot say, since it falls
/// back to 0 for unknown ids.
bool hasProfile(const char* id);

}  // namespace occam
