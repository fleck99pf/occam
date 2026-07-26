#include "core/key_names.hpp"

namespace occam {
namespace {

// Windows virtual-key codes, spelled out rather than including windows.h so
// this stays a plain lookup table with no platform headers in the core.
constexpr int kBack = 0x08;
constexpr int kTab = 0x09;
constexpr int kReturn = 0x0D;
constexpr int kPause = 0x13;
constexpr int kCapital = 0x14;
constexpr int kEscape = 0x1B;
constexpr int kSpace = 0x20;
constexpr int kPrior = 0x21;
constexpr int kNext = 0x22;
constexpr int kEnd = 0x23;
constexpr int kHome = 0x24;
constexpr int kLeft = 0x25;
constexpr int kUp = 0x26;
constexpr int kRight = 0x27;
constexpr int kDown = 0x28;
constexpr int kSnapshot = 0x2C;
constexpr int kInsert = 0x2D;
constexpr int kDelete = 0x2E;
constexpr int kLWin = 0x5B;
constexpr int kRWin = 0x5C;
constexpr int kApps = 0x5D;
constexpr int kNumpad0 = 0x60;
constexpr int kMultiply = 0x6A;
constexpr int kAdd = 0x6B;
constexpr int kSubtract = 0x6D;
constexpr int kDecimal = 0x6E;
constexpr int kDivide = 0x6F;
constexpr int kF1 = 0x70;
constexpr int kNumLock = 0x90;
constexpr int kScroll = 0x91;
constexpr int kLShift = 0xA0;
constexpr int kRShift = 0xA1;
constexpr int kLControl = 0xA2;
constexpr int kRControl = 0xA3;
constexpr int kLMenu = 0xA4;
constexpr int kRMenu = 0xA5;
constexpr int kVolumeMute = 0xAD;
constexpr int kMediaNext = 0xB0;
constexpr int kMediaPrev = 0xB1;
constexpr int kMediaPlay = 0xB3;
constexpr int kOem1 = 0xBA;       // ;:
constexpr int kOemPlus = 0xBB;    // =+
constexpr int kOemComma = 0xBC;   // ,<
constexpr int kOemMinus = 0xBD;   // -_
constexpr int kOemPeriod = 0xBE;  // .>
constexpr int kOem2 = 0xBF;       // /?
constexpr int kOem3 = 0xC0;       // `~
constexpr int kOem4 = 0xDB;       // [{
constexpr int kOem5 = 0xDC;       // backslash
constexpr int kOem6 = 0xDD;       // ]}
constexpr int kOem7 = 0xDE;       // '"

// Names below are the ones the Ornata V2 actually reports, verified by dumping
// its LED list rather than guessed. Alternates cover other keyboards.
#define NAMES(...) []{ static const char* n[] = {__VA_ARGS__, nullptr}; return n; }()

}  // namespace

const char* const* ledNamesForVirtualKey(int vk)
{
    static const char* letters[26][2] = {
        {"Key: A"}, {"Key: B"}, {"Key: C"}, {"Key: D"}, {"Key: E"}, {"Key: F"},
        {"Key: G"}, {"Key: H"}, {"Key: I"}, {"Key: J"}, {"Key: K"}, {"Key: L"},
        {"Key: M"}, {"Key: N"}, {"Key: O"}, {"Key: P"}, {"Key: Q"}, {"Key: R"},
        {"Key: S"}, {"Key: T"}, {"Key: U"}, {"Key: V"}, {"Key: W"}, {"Key: X"},
        {"Key: Y"}, {"Key: Z"}};
    static const char* digits[10][2] = {
        {"Key: 0"}, {"Key: 1"}, {"Key: 2"}, {"Key: 3"}, {"Key: 4"},
        {"Key: 5"}, {"Key: 6"}, {"Key: 7"}, {"Key: 8"}, {"Key: 9"}};
    static const char* functions[12][2] = {
        {"Key: F1"}, {"Key: F2"}, {"Key: F3"}, {"Key: F4"},
        {"Key: F5"}, {"Key: F6"}, {"Key: F7"}, {"Key: F8"},
        {"Key: F9"}, {"Key: F10"}, {"Key: F11"}, {"Key: F12"}};
    static const char* numpad[10][2] = {
        {"Key: Number Pad 0"}, {"Key: Number Pad 1"}, {"Key: Number Pad 2"},
        {"Key: Number Pad 3"}, {"Key: Number Pad 4"}, {"Key: Number Pad 5"},
        {"Key: Number Pad 6"}, {"Key: Number Pad 7"}, {"Key: Number Pad 8"},
        {"Key: Number Pad 9"}};

    if (vk >= 'A' && vk <= 'Z')
        return letters[vk - 'A'];
    if (vk >= '0' && vk <= '9')
        return digits[vk - '0'];
    if (vk >= kF1 && vk < kF1 + 12)
        return functions[vk - kF1];
    if (vk >= kNumpad0 && vk < kNumpad0 + 10)
        return numpad[vk - kNumpad0];

    switch (vk)
    {
    case kEscape:   return NAMES("Key: Escape");
    case kSpace:    return NAMES("Key: Space");
    case kReturn:   return NAMES("Key: Enter");
    case kBack:     return NAMES("Key: Backspace");
    case kTab:      return NAMES("Key: Tab");
    case kCapital:  return NAMES("Key: Caps Lock");

    // Modifiers. Raw Input reports the generic VK_SHIFT/CONTROL/MENU, so the
    // caller must resolve those to a side before looking them up here.
    case kLShift:   return NAMES("Key: Left Shift");
    case kRShift:   return NAMES("Key: Right Shift");
    case kLControl: return NAMES("Key: Left Control");
    case kRControl: return NAMES("Key: Right Control");
    case kLMenu:    return NAMES("Key: Left Alt");
    case kRMenu:    return NAMES("Key: Right Alt");
    case kLWin:     return NAMES("Key: Left Windows");
    case kRWin:     return NAMES("Key: Right Windows");
    case kApps:     return NAMES("Key: Menu");

    case kUp:       return NAMES("Key: Up Arrow");
    case kDown:     return NAMES("Key: Down Arrow");
    case kLeft:     return NAMES("Key: Left Arrow");
    case kRight:    return NAMES("Key: Right Arrow");
    case kInsert:   return NAMES("Key: Insert");
    case kDelete:   return NAMES("Key: Delete");
    case kHome:     return NAMES("Key: Home");
    case kEnd:      return NAMES("Key: End");
    case kPrior:    return NAMES("Key: Page Up");
    case kNext:     return NAMES("Key: Page Down");

    case kSnapshot: return NAMES("Key: Print Screen");
    case kScroll:   return NAMES("Key: Scroll Lock");
    case kPause:    return NAMES("Key: Pause/Break", "Key: Pause");
    case kNumLock:  return NAMES("Key: Num Lock");

    case kDivide:   return NAMES("Key: Number Pad /");
    case kMultiply: return NAMES("Key: Number Pad *");
    case kSubtract: return NAMES("Key: Number Pad -");
    case kAdd:      return NAMES("Key: Number Pad +");
    case kDecimal:  return NAMES("Key: Number Pad .");

    case kMediaPrev: return NAMES("Key: Media Previous");
    case kMediaNext: return NAMES("Key: Media Next");
    case kMediaPlay: return NAMES("Key: Media Play/Pause");
    case kVolumeMute: return NAMES("Key: Media Mute");

    // Punctuation: the Ornata names these by the printed character. The longer
    // spellings are what other OpenRGB layouts use.
    case kOem1:      return NAMES("Key: ;", "Key: Semicolon");
    case kOemPlus:   return NAMES("Key: =", "Key: Equals");
    case kOemComma:  return NAMES("Key: ,", "Key: Comma");
    case kOemMinus:  return NAMES("Key: -", "Key: Minus");
    case kOemPeriod: return NAMES("Key: .", "Key: Period");
    case kOem2:      return NAMES("Key: /", "Key: Forward Slash");
    case kOem3:      return NAMES("Key: `", "Key: Grave");
    case kOem4:      return NAMES("Key: [", "Key: Left Bracket");
    case kOem5:      return NAMES("Key: \\ (ANSI)", "Key: \\", "Key: Back Slash");
    case kOem6:      return NAMES("Key: ]", "Key: Right Bracket");
    case kOem7:      return NAMES("Key: '", "Key: Quote");

    default: return nullptr;
    }
}

}  // namespace occam
