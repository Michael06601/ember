#pragma once
#include "Math.h"
#include <array>

namespace ember {

enum class Key : unsigned char {
    MouseLeft = 0x01,
    MouseRight = 0x02,
    MouseMiddle = 0x04,
    Backspace = 0x08,
    Tab = 0x09,
    Enter = 0x0D,
    Shift = 0x10,
    Ctrl = 0x11,
    Escape = 0x1B,
    Space = 0x20,
    Left = 0x25,
    Up = 0x26,
    Right = 0x27,
    Down = 0x28,
    Num0 = '0',
    Num1,
    Num2,
    Num3,
    Num4,
    Num5,
    Num6,
    Num7,
    Num8,
    Num9,
    A = 'A',
    B,
    C,
    D,
    E,
    F,
    G,
    H,
    I,
    J,
    K,
    L,
    M,
    N,
    O,
    P,
    Q,
    R,
    S,
    T,
    U,
    V,
    W,
    X,
    Y,
    Z,
    F1 = 0x70,
    F2,
    F3,
    F4,
    F5,
    F6,
    F7,
    F8,
    F9,
    F10,
    F11,
    F12,
};

class Input {
public:
    bool down(Key k) const { return m_down[index(k)]; }
    bool pressed(Key k) const { return m_pressed[index(k)]; }
    bool released(Key k) const { return m_released[index(k)]; }

    float axis(Key negative, Key positive) const { return float(down(positive)) - float(down(negative)); }

    Vec2 mouseDelta;
    float wheelDelta = 0;

    void beginFrame() {
        m_pressed.fill(false);
        m_released.fill(false);
        mouseDelta = {};
        wheelDelta = 0;
    }
    void setKey(unsigned code, bool isDown) {
        if (code >= m_down.size() || m_down[code] == isDown) return;
        m_down[code] = isDown;
        (isDown ? m_pressed : m_released)[code] = true;
    }
    void releaseAll() {
        for (unsigned i = 0; i < m_down.size(); ++i) setKey(i, false);
    }

private:
    static size_t index(Key k) { return static_cast<size_t>(k); }
    std::array<bool, 256> m_down{}, m_pressed{}, m_released{};
};

}
