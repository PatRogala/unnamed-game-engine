#ifndef REAL_PLATFORM_KEY_HPP
#define REAL_PLATFORM_KEY_HPP

#include <cstddef>
#include <cstdint>

namespace real::platform {

// A physical key, named after what it prints on a US QWERTY layout. The values are USB HID
// keyboard usage IDs (usage page 0x07), so a key keeps its value on every keyboard layout.
// Only the keys the engine currently names are listed; other physical keys still have a
// value and can be queried by casting it.
// NOLINTNEXTLINE(performance-enum-size): unnamed keys go up to kKeyCount - 1, which needs 16 bits.
enum class Key : std::uint16_t {
    A = 4,
    B = 5,
    C = 6,
    D = 7,
    E = 8,
    F = 9,
    G = 10,
    H = 11,
    I = 12,
    J = 13,
    K = 14,
    L = 15,
    M = 16,
    N = 17,
    O = 18,
    P = 19,
    Q = 20,
    R = 21,
    S = 22,
    T = 23,
    U = 24,
    V = 25,
    W = 26,
    X = 27,
    Y = 28,
    Z = 29,
    Digit1 = 30,
    Digit2 = 31,
    Digit3 = 32,
    Digit4 = 33,
    Digit5 = 34,
    Digit6 = 35,
    Digit7 = 36,
    Digit8 = 37,
    Digit9 = 38,
    Digit0 = 39,
    Enter = 40,
    Escape = 41,
    Backspace = 42,
    Tab = 43,
    Space = 44,
    F1 = 58,
    F2 = 59,
    F3 = 60,
    F4 = 61,
    F5 = 62,
    F6 = 63,
    F7 = 64,
    F8 = 65,
    F9 = 66,
    F10 = 67,
    F11 = 68,
    F12 = 69,
    Delete = 76,
    Right = 79,
    Left = 80,
    Down = 81,
    Up = 82,
    LeftCtrl = 224,
    LeftShift = 225,
    LeftAlt = 226,
    RightCtrl = 228,
    RightShift = 229,
    RightAlt = 230,
};

// One more than the largest value a key can have.
inline constexpr std::size_t kKeyCount = 512;

enum class MouseButton : std::uint8_t {
    Left = 1,
    Middle = 2,
    Right = 3,
    X1 = 4,
    X2 = 5,
};

// One more than the largest value a mouse button can have.
inline constexpr std::size_t kMouseButtonCount = 6;

} // namespace real::platform

#endif // REAL_PLATFORM_KEY_HPP
