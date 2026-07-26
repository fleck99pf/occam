#pragma once

#include "core/engine.hpp"

// Diagnostic modes, split out of main.cpp so the entry point is about starting
// the app rather than about testing it.
//
// These need real hardware and a running OpenRGB, which is deliberate: every
// serious bug in this project has been an integration bug, and each of these
// exists because something went wrong that unit tests could not have seen.
// Pure-logic tests live in tests/ instead.

namespace occam::diagnostics {

/// Switch to Off and confirm every device actually went dark.
///
/// Catches a device stranded on a stale frame -- invisible from write counts,
/// which all reported success while the lights disagreed.
int selfTest(Engine& engine);

/// Confirm keys map to LEDs, and that reactivity respects per-device
/// participation. Measures a no-input control first, because an animated ambient
/// effect drifts on its own and drift is otherwise indistinguishable from a
/// reaction.
int keyTest(Engine& engine);

/// Drop each device in turn and confirm it recovers without stalling the others.
int hotplugTest(Engine& engine);

/// Render every effect headlessly and report brightness and coverage. Answers
/// "too intense" and "reads as a wash" numerically.
int effectStat(float seconds);

/// Print one effect as ASCII, one character per canvas cell. Answers questions
/// about *layout*, which a brightness average cannot see.
int previewEffect(const char* profileId, float atTime);

}  // namespace occam::diagnostics
