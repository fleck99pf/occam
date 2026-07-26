#include "core/key_names.hpp"

namespace occam {
namespace {

// Windows virtual-key codes, spelled out rather than including windows.h so
// this stays a plain lookup table with no platform headers in the core.
constexpr int VK_BACK_ = 0x08;
constexpr int VK_TAB_ = 0x09;
constexpr int VK_RETURN_ = 0x0D;
constexpr int VK_CAPITAL_ = 0x14;
constexpr int VK_ESCAPE_ = 0x1B;
constexpr int VK_SPACE_ = 0x20;
constexpr int VK_PRIOR_ = 0x21;
constexpr int VK_NEXT_ = 0x22;
constexpr int VK_END_ = 0x23;
constexpr int VK_HOME_ = 0x24;
constexpr int VK_LEFT_ = 0x25;
constexpr int VK_UP_ = 0x26;
constexpr int VK_RIGHT_ = 0x27;
constexpr int VK_DOWN_ = 0x28;
constexpr int VK_INSERT_ = 0x2D;
constexpr int VK_DELETE_ = 0x2E;
constexpr int VK_LSHIFT_ = 0xA0;
constexpr int VK_RSHIFT_ = 0xA1;
constexpr int VK_LCONTROL_ = 0xA2;
constexpr int VK_RCONTROL_ = 0xA3;
constexpr int VK_LMENU_ = 0xA4;
constexpr int VK_RMENU_ = 0xA5;
constexpr int VK_LWIN_ = 0x5B;
constexpr int VK_RWIN_ = 0x5C;
constexpr int VK_APPS_ = 0x5D;
constexpr int VK_F1_ = 0x70;

constexpr int VK_OEM_1_ = 0xBA;       // ;:
constexpr int VK_OEM_PLUS_ = 0xBB;    // =+
constexpr int VK_OEM_COMMA_ = 0xBC;   // ,<
constexpr int VK_OEM_MINUS_ = 0xBD;   // -_
constexpr int VK_OEM_PERIOD_ = 0xBE;  // .>
constexpr int VK_OEM_2_ = 0xBF;       // /?
constexpr int VK_OEM_3_ = 0xC0;       // `~
constexpr int VK_OEM_4_ = 0xDB;       // [{
constexpr int VK_OEM_5_ = 0xDC;       // backslash
constexpr int VK_OEM_6_ = 0xDD;       // ]}
constexpr int VK_OEM_7_ = 0xDE;       // '"

}  // namespace

const char* ledNameForVirtualKey(int vk)
{
    // Letters and digits are contiguous and share their ASCII values, so they
    // fall out of a small static table rather than 36 explicit cases.
    static const char* letters[26] = {
        "Key: A", "Key: B", "Key: C", "Key: D", "Key: E", "Key: F", "Key: G",
        "Key: H", "Key: I", "Key: J", "Key: K", "Key: L", "Key: M", "Key: N",
        "Key: O", "Key: P", "Key: Q", "Key: R", "Key: S", "Key: T", "Key: U",
        "Key: V", "Key: W", "Key: X", "Key: Y", "Key: Z"};
    static const char* digits[10] = {
        "Key: 0", "Key: 1", "Key: 2", "Key: 3", "Key: 4",
        "Key: 5", "Key: 6", "Key: 7", "Key: 8", "Key: 9"};
    static const char* functions[12] = {
        "Key: F1", "Key: F2", "Key: F3", "Key: F4", "Key: F5", "Key: F6",
        "Key: F7", "Key: F8", "Key: F9", "Key: F10", "Key: F11", "Key: F12"};

    if (vk >= 'A' && vk <= 'Z')
        return letters[vk - 'A'];
    if (vk >= '0' && vk <= '9')
        return digits[vk - '0'];
    if (vk >= VK_F1_ && vk < VK_F1_ + 12)
        return functions[vk - VK_F1_];

    switch (vk)
    {
    case VK_ESCAPE_:   return "Key: Escape";
    case VK_SPACE_:    return "Key: Space";
    case VK_RETURN_:   return "Key: Enter";
    case VK_BACK_:     return "Key: Backspace";
    case VK_TAB_:      return "Key: Tab";
    case VK_CAPITAL_:  return "Key: Caps Lock";
    case VK_LSHIFT_:   return "Key: Left Shift";
    case VK_RSHIFT_:   return "Key: Right Shift";
    case VK_LCONTROL_: return "Key: Left Control";
    case VK_RCONTROL_: return "Key: Right Control";
    case VK_LMENU_:    return "Key: Left Alt";
    case VK_RMENU_:    return "Key: Right Alt";
    case VK_LWIN_:     return "Key: Left Windows";
    case VK_RWIN_:     return "Key: Right Windows";
    case VK_APPS_:     return "Key: Menu";
    case VK_UP_:       return "Key: Up Arrow";
    case VK_DOWN_:     return "Key: Down Arrow";
    case VK_LEFT_:     return "Key: Left Arrow";
    case VK_RIGHT_:    return "Key: Right Arrow";
    case VK_INSERT_:   return "Key: Insert";
    case VK_DELETE_:   return "Key: Delete";
    case VK_HOME_:     return "Key: Home";
    case VK_END_:      return "Key: End";
    case VK_PRIOR_:    return "Key: Page Up";
    case VK_NEXT_:     return "Key: Page Down";

    case VK_OEM_1_:      return "Key: Semicolon";
    case VK_OEM_PLUS_:   return "Key: Equals";
    case VK_OEM_COMMA_:  return "Key: Comma";
    case VK_OEM_MINUS_:  return "Key: Minus";
    case VK_OEM_PERIOD_: return "Key: Period";
    case VK_OEM_2_:      return "Key: Forward Slash";
    case VK_OEM_3_:      return "Key: `";
    case VK_OEM_4_:      return "Key: Left Bracket";
    case VK_OEM_5_:      return "Key: Back Slash";
    case VK_OEM_6_:      return "Key: Right Bracket";
    case VK_OEM_7_:      return "Key: Quote";

    default: return nullptr;
    }
}

}  // namespace occam
