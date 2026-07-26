#pragma once

namespace occam {

/// OpenRGB's LED name for a Windows virtual-key code, or nullptr if unmapped.
///
/// OpenRGB names keyboard LEDs like "Key: A" and "Key: Escape", which is the
/// only stable bridge between "a key was pressed" and "which LED lights up" --
/// the matrix gives geometry but not identity.
///
/// Deliberately maps only physical keys to positions. Nothing here reconstructs
/// typed text: the caller wants a coordinate, and a coordinate is all it gets.
const char* ledNameForVirtualKey(int virtualKey);

}  // namespace occam
