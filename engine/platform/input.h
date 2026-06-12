// Absurd Engine — platform/input.h
// Keyboard state, polled-style.
//
// Design: games overwhelmingly want "is the key down right now?" (held
// thrust) and "did it go down THIS frame?" (fire once per press), not an
// event queue. So the platform layer translates OS events into this snapshot
// struct, and gameplay code polls it. Three parallel bit-arrays:
//   down[k]     — held at this moment
//   pressed[k]  — transitioned up->down since last frame (edge trigger)
//   released[k] — transitioned down->up since last frame
// pressed/released are cleared at the top of every pump; down persists.
//
// Keys are an engine-side enum, not OS keycodes, so gameplay code is
// platform-independent. The set is deliberately small (what 2D games use);
// extending it is a three-line change per key (enum, backend mapping, done).
#pragma once

#include "../core/types.h"

#include <cstring>

namespace absurd {

enum class Key : u8 {
    A, B, C, D, E, F, G, H, I, J, K, L, M,
    N, O, P, Q, R, S, T, U, V, W, X, Y, Z,
    Num0, Num1, Num2, Num3, Num4, Num5, Num6, Num7, Num8, Num9,
    Left, Right, Up, Down,
    Space, Enter, Escape, Tab, LShift,
    COUNT
};

struct Input {
    bool down[(usize)Key::COUNT] = {};
    bool pressed[(usize)Key::COUNT] = {};
    bool released[(usize)Key::COUNT] = {};
    bool quit_requested = false;

    bool is_down(Key k) const { return down[(usize)k]; }
    bool was_pressed(Key k) const { return pressed[(usize)k]; }
    bool was_released(Key k) const { return released[(usize)k]; }

    // Called by the platform backend at the start of each pump.
    void begin_frame() {
        std::memset(pressed, 0, sizeof(pressed));
        std::memset(released, 0, sizeof(released));
    }

    // Called by the platform backend per key event. The `if` guards against
    // OS key-repeat events re-triggering "pressed".
    void on_key(Key k, bool is_down_now) {
        usize i = (usize)k;
        if (is_down_now && !down[i]) pressed[i] = true;
        if (!is_down_now && down[i]) released[i] = true;
        down[i] = is_down_now;
    }
};

} // namespace absurd
