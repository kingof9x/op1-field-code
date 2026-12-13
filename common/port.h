// Helpers for running an OP-XY engine on the OP-1 Field through open-field (MIT, this repository).
//
// The OP-XY renders 64 frames at 44,100 a second; an open-field engine renders 128 frames at 88,200 a second. Both
// blocks are 1.45 ms, so an OP-XY engine runs here unchanged, block for block, at its own rate, and its 64 frames
// are brought up to 128 by a small half-band interpolator. Its tables, envelopes and coefficients stay exactly as
// they were made.
#pragma once
#include <opxy/q31.hpp>

namespace port {
using opxy::i32;
using opxy::u32;
using opxy::q31::multiply;

// n / d by shifts and subtractions: a pack links no runtime division.
inline u32 udiv(u32 n, u32 d) {
    if (!d) return 0xffffffffu;
    u32 q = 0, r = 0;
    for (int b = 31; b >= 0; --b) {
        r = (r << 1) | ((n >> b) & 1u);
        if (r >= d) { r -= d; q |= 1u << b; }
    }
    return q;
}

// Twice the rate: each input frame passes as it is, and a frame halfway between each pair is made by an 8-tap
// windowed sinc (Blackman). Four frames of delay at 44.1 kHz, 91 us.
struct Up2 { i32 history[7]; };
const i32 up2_tap[4] = {1282224436, -252650479, 47023062, -2855196};  // Q31, sum x 2 = 1

inline void up2(Up2& s, const i32* in, i32* out) {
    i32 b[71];
    for (unsigned i = 0; i < 7; ++i) b[i] = s.history[i];
    for (unsigned i = 0; i < 64; ++i) b[i + 7] = in[i];
    for (unsigned n = 0; n < 64; ++n) {
        out[2 * n] = b[n + 3];
        // Each pair is summed at half scale so that two full-scale frames cannot overflow.
        i32 y = multiply((b[n + 3] >> 1) + (b[n + 4] >> 1), up2_tap[0]);
        y += multiply((b[n + 2] >> 1) + (b[n + 5] >> 1), up2_tap[1]);
        y += multiply((b[n + 1] >> 1) + (b[n + 6] >> 1), up2_tap[2]);
        y += multiply((b[n] >> 1) + (b[n + 7] >> 1), up2_tap[3]);
        out[2 * n + 1] = opxy::q31::shift_left(y, 1);
    }
    for (unsigned i = 0; i < 7; ++i) s.history[i] = b[64 + i];
}

// A knob word (0 to 32767, the pack's own numbers) as the OP-XY's Q31 control (0 to full).
inline i32 q31_of(int v) {
    if (v <= 0) return 0;
    if (v >= 32767) return 0x7fffffff;
    return (v << 16) | (v << 1);
}
// One of three choices (0, 1, 2) as the OP-XY's Q31 control that picks it.
inline i32 q31_of_choice(int v) { return v <= 0 ? 0 : v == 1 ? 0x40000000 : 0x7fffffff; }
}
