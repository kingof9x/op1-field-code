// What the three effect packs (sync delay, tape echo, spew) share on the OP-1 Field (MIT, this repository): the
// unit's audio to and from fxcore.h's, mixing, what a page is told of the sound, and the small Clawds the pages draw.
#pragma once
#include "clawd.h"
#include "fxcore.h"

namespace fx {
typedef unsigned u32;
enum { FRAMES = 64, BLOCK_LEVEL_8 = 44, FRAME_LEVEL_4 = 40, UNITY = 65536 };

// a + b, held at full scale.
inline int add(int a, int b) {
    const u32 s = (u32)a + (u32)b;
    const u32 over = 0u - ((~((u32)a ^ (u32)b) & ((u32)a ^ s)) >> 31);
    return (int)((s & ~over) | ((((u32)a >> 31) + 0x7fffffffu) & over));
}
// x times g / 65536, g from 0 to 65536, rounded toward 0.
inline int scaled(int x, u32 g) {
    const u32 sign = 0u - ((u32)x >> 31), m = ((u32)x ^ sign) - sign;
    const u32 p = (m >> 16) * g + (((m & 0xffffu) * g) >> 16);
    return (int)((p ^ sign) - sign);
}
inline int held(int v, int low, int high) { return v < low ? low : v > high ? high : v; }
// 0 to 100 as a gain in 65536ths, and in Q15 (100 is 65536, and 32768).
inline u32 gain(int hundredths) { return ((u32)hundredths * 167772u + 128u) >> 8; }
inline int q15(int hundredths) { return (int)(((u32)hundredths * 83886u + 128u) >> 8); }
// The block's `period` (a 96th of a beat in frames times 2^18) as fxcore's tick: frames times 256.
inline u32 tick_q8(u32 period) { return period >> 10; }

// The block's two sides as fxcore's Q15, in the pack's own scratch (one audio thread: never two blocks at once).
struct Scratch { int left[FRAMES], right[FRAMES]; short level[FRAMES]; };
inline u32 take(Scratch& s, const int* left, const int* right, u32 frames) {
    u32 loud = 0;
    for (u32 i = 0; i < frames; ++i) {
        const int l = left[i] >> 16, r = right[i] >> 16;
        s.left[i] = l;
        s.right[i] = r;
        loud |= (u32)(l < 0 ? -l : l) | (u32)(r < 0 ? -r : r);
    }
    return loud;                                          // no smaller than the loudest sample, and under twice it
}

// What the page is told of the sound, by the place whose page is up: single words the audio thread writes.
struct Seen {
    volatile u32 where, how;      // shown()'s
    volatile u32 loud;            // the loudest input since the page last looked, Q15
    volatile u32 time, steps, held, period;
};

// The page's ear: when did a sound start? The last six starts, in the frame's ms.
struct Ear {
    enum { STARTS = 6 };
    u32 at[STARTS], next, slow, last, level;
    void listen(Seen& seen, u32 ms) {
        const u32 loud = seen.loud;
        seen.loud = 0;
        level = loud;
        if (loud > 1200u && loud > slow * 2u && ms - last > 100u) {
            at[next] = ms;
            next = next + 1u == (u32)STARTS ? 0u : next + 1u;
            last = ms;
        }
        slow = loud > slow ? loud : slow - (slow >> 3);
    }
    // ms since the latest start, or a long while.
    u32 since(u32 ms) const { return last ? ms - last : 60000u; }
};

// A small Clawd in one flat colour, `s` pixels a unit: an echo of the big one. (x, y) is the body's top left.
inline void small(void* canvas, int x, int y, int s, unsigned colour, int up) {
    static const signed char LEG[4] = {1, 3, 8, 10};
    op1f_paint_box(canvas, x, y - up, 12 * s, 8 * s, colour);
    op1f_paint_box(canvas, x - 2 * s, y - up + (up ? 2 : 4) * s, 2 * s, 2 * s, colour);
    op1f_paint_box(canvas, x + 12 * s, y - up + (up ? 2 : 4) * s, 2 * s, 2 * s, colour);
    for (int i = 0; i < 4; ++i) op1f_paint_box(canvas, x + LEG[i] * s, y - up + 8 * s, s, 2 * s, colour);
    op1f_paint_box(canvas, x + 2 * s, y - up + 2 * s, s, 2 * s, clawd::BLACK);
    op1f_paint_box(canvas, x + 9 * s, y - up + 2 * s, s, 2 * s, clawd::BLACK);
}

// A block's `period` as ms for `ticks` 96ths of a beat (for the page's own clock): frames x 2^18 -> ms.
inline u32 ticks_ms(u32 period, u32 ticks) {
    const u32 frames = ((period >> 6) * ticks) >> 12;
    return (frames * 743u) >> 15;                         // 1000 / 44100
}
}
