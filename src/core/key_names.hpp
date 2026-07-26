#pragma once

namespace occam {

/// Candidate OpenRGB LED names for a Windows virtual-key code.
///
/// Returns a nullptr-terminated list, because LED naming is a property of the
/// device's OpenRGB layout rather than a standard: the Ornata calls backslash
/// "Key: \\ (ANSI)", other keyboards spell it differently. Trying several
/// candidates keeps the mapping working across devices instead of silently
/// losing keys, which is how the punctuation row went unmapped unnoticed.
///
/// Returns nullptr if this key has no known LED.
const char* const* ledNamesForVirtualKey(int virtualKey);

}  // namespace occam
