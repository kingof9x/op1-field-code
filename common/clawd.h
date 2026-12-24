// The Clawd screens' shared drawing (MIT, this repository): Clawd in flat pixel art, scenery in grey halftone dots
// and in characters of the base's font, and the page's furniture (name, a tag with a note, four knob slots).
//
// Written for the unit's display thread: whole numbers only, nothing divided but by powers of two, no runtime calls.
// Scenery goes out a row at a time (one op1f_paint_text a colour, one op1f_paint_block a row of dots), so a full
// screen of it takes tens of calls, not thousands. Angles are 65536 a turn and sines Q14; knob values are 0 to 32767.
#pragma once
#include "screen.h"

namespace clawd {
typedef unsigned u32;
typedef unsigned short u16;

const unsigned BLACK = OP1F_COLOUR(0, 0, 0), BLUE = screen::BLUE, OCHRE = screen::OCHRE, GREY = screen::GREY, RED = screen::RED,
               WHITE = screen::WHITE, DIM = screen::DIM, FAINT = OP1F_COLOUR(0x1c, 0x1f, 0x22), MID = OP1F_COLOUR(0x6a, 0x6f, 0x73),
               LIGHT = OP1F_COLOUR(0xcd, 0xd0, 0xc2), LIGHT_BLUE = OP1F_COLOUR(0x7a, 0xa4, 0xcc),
               LIGHT_OCHRE = OP1F_COLOUR(0xc9, 0xa2, 0x71), ORANGE = OP1F_COLOUR(0xd9, 0x77, 0x57),   // Clawd
               ACID = OP1F_COLOUR(0xf5, 0xcf, 0x3a), GREEN = OP1F_COLOUR(0x4f, 0x9a, 0x68);

inline int clamp(int v, int low, int high) { return v < low ? low : v > high ? high : v; }
inline int sine(int turn) {
    const int i = (turn >> 11) & 31, f = turn & 2047;
    return screen::SINE[i] + (((screen::SINE[i + 1] - screen::SINE[i]) * f) >> 11);
}
inline int cosine(int turn) { return sine(turn + 16384); }
// A scattered number from two, 0 to 255: the same pair always gives the same.
inline int scatter(u32 a, u32 b) {
    u32 h = a * 374761393u + b * 668265263u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return (int)((h ^ (h >> 16)) >> 24);
}
// n / d by shifts and subtractions.
inline u32 udiv(u32 n, u32 d) {
    if (!d) return 0xffffffffu;
    u32 q = 0, r = 0;
    for (int b = 31; b >= 0; --b) {
        r = (r << 1) | ((n >> b) & 1u);
        if (r >= d) { r -= d; q |= 1u << b; }
    }
    return q;
}
// An angle that turns with the clock: `rate` 256ths of 65536ths of a turn a millisecond (65536000 / rate = ms a turn / 256).
inline int spin(u32 ms, u32 rate) { return (int)(((ms * rate) >> 8) & 65535u); }
// e^(-age / tau), Q15: fifteen halvings and a straight line between them. tau in ms, 1 to 4000.
inline int fade(u32 age, u32 tau) {
    if (age > 20000u) return 0;
    const u32 x = udiv(age * 369u, tau);                 // age / tau / ln 2, Q8
    const u32 whole = x >> 8, part = x & 255u;
    if (whole > 14u) return 0;
    return (int)((32767u - ((part * 16384u) >> 8)) >> whole);
}
inline bool blink(u32 ms) { return (ms & 4095u) < 130u; }

inline void centred(void* canvas, int middle, int y, const char* text, unsigned colour, int scale) {
    op1f_paint_text(canvas, middle - (screen::width(text, scale) >> 1), y, text, colour, scale);
}

// ---------------------------------------------------------------- characters

// A picture made of the font's characters on a 6 x 8 grid: put() what stands where, then paint() it.
struct Field {
    enum { COLUMNS = 80, ROWS = 17, COLOURS = 6 };
    char at[ROWS][COLUMNS];
    unsigned char ink[ROWS][COLUMNS];                    // 0 nothing, else a colour's place + 1
    void clear() {
        u32* a = (u32*)(void*)&at[0][0];
        u32* b = (u32*)(void*)&ink[0][0];
        for (u32 i = 0; i < (u32)(ROWS * COLUMNS) / 4u; ++i) { a[i] = 0x20202020u; b[i] = 0; }
    }
    void put(int column, int row, char c, int colour) {
        if ((unsigned)column >= (unsigned)COLUMNS || (unsigned)row >= (unsigned)ROWS) return;
        at[row][column] = c;
        ink[row][column] = (unsigned char)(colour + 1);
    }
    void paint(void* canvas, int x, int y, const unsigned* colours) const {
        char line[COLUMNS + 1];
        for (int r = 0; r < ROWS; ++r) {
            int first[COLOURS], last[COLOURS];
            for (int k = 0; k < COLOURS; ++k) { first[k] = COLUMNS; last[k] = -1; }
            for (int c = 0; c < COLUMNS; ++c) {
                const int k = (int)ink[r][c] - 1;
                if (k < 0) continue;
                if (c < first[k]) first[k] = c;
                last[k] = c;
            }
            for (int k = 0; k < COLOURS; ++k) {
                if (last[k] < 0) continue;
                int n = 0;
                for (int c = first[k]; c <= last[k]; ++c) line[n++] = (int)ink[r][c] - 1 == k ? at[r][c] : ' ';
                line[n] = 0;
                op1f_paint_text(canvas, x + first[k] * 6, y + r * 8, line, colours[k], 1);
            }
        }
    }
};
static Field field __attribute__((aligned(4), unused));

// ---------------------------------------------------------------- halftone dots

static union { u32 words[720]; u16 at[3 * 480]; } dots;      // three rows of the screen; 0 lets what is under show

inline void clear_dots() { for (u32 i = 0; i < 720u; ++i) dots.words[i] = 0; }

// Scenery in dots of one to three pixels, one every 8, from y0 down to before y1. shade(x, y) answers 0 (none) to 256.
template <typename Shade> inline void halftone(void* canvas, int y0, int y1, const Shade& shade) {
    for (int y = y0; y < y1; y += 8) {
        clear_dots();
        bool any = false;
        for (int x = 4; x < 480; x += 8) {
            const int k = shade(x, y);
            if (k <= 20) continue;
            any = true;
            const u16 c = (u16)(k > 128 ? MID : DIM);
            u16* p = dots.at + 480 + x;
            p[0] = c;
            if (k <= 84) continue;
            p[-1] = p[-480] = p[-481] = c;
            if (k <= 169) continue;
            p[1] = p[-479] = p[479] = p[480] = p[481] = c;
        }
        if (any) op1f_paint_block(canvas, 0, y - 1, 480, 3, dots.at, 480, 0);
    }
}

// ---------------------------------------------------------------- Clawd

enum Eyes { OPEN, SHUT, HAPPY, BOLTS, SHADES };
enum { NO_ARM = -99, NO_LEGS = -2, STAND = -1 };

struct Pose {
    int eyes, left, right;      // an arm: 0 straight out, above 0 raised so many units, below 0 lowered, NO_ARM none
    int look, squash;           // the eyes' shift in half units; pixels pressed down
    int legs;                   // STAND, NO_LEGS, or a walk's angle, 0 to 65535
    int phones;
    Pose() : eyes(OPEN), left(0), right(0), look(0), squash(0), legs(STAND), phones(0) {}
};

inline void arm(void* canvas, int x, int y, int s, int side, int lift) {
    if (lift == NO_ARM) return;
    const int out = side < 0 ? x - 2 * s : x + 12 * s;
    if (lift == 0) {
        op1f_paint_box(canvas, out, y + 4 * s, 2 * s, 2 * s, ORANGE);
        return;
    }
    op1f_paint_box(canvas, side < 0 ? x - s : x + 12 * s, y + 4 * s, s, 2 * s, ORANGE);
    op1f_paint_box(canvas, side < 0 ? out : out + s, y + (4 - lift) * s, s, 2 * s + (lift > 0 ? (lift * s) >> 1 : 0), ORANGE);
}

// Clawd: a body of 12 x 8 units, its top-left at (x, y), `s` (even) pixels a unit; two units of leg below, two of arm beside.
inline void body(void* canvas, int x, int y, int s, const Pose& pose) {
    const int h = s >> 1, tall = 8 * s - pose.squash;
    y += pose.squash;
    static const signed char LEG[4] = {1, 3, 8, 10};
    if (pose.legs != NO_LEGS)
        for (int i = 0; i < 4; ++i) {
            int up = pose.legs < 0 ? 0 : (sine(pose.legs + (i & 1) * 32768) * s) >> 14;
            if (up < 0) up = 0;
            op1f_paint_box(canvas, x + LEG[i] * s, y + tall, s, 2 * s - up, ORANGE);
        }
    op1f_paint_box(canvas, x, y, 12 * s, tall, ORANGE);
    arm(canvas, x, y, s, -1, pose.left);
    arm(canvas, x, y, s, 1, pose.right);
    const int ey = y + 2 * s - (pose.squash >> 1);
    if (pose.eyes == SHADES) {
        op1f_paint_box(canvas, x + h, ey - h, 11 * s, h, BLACK);
        for (int i = 0; i < 2; ++i) {
            const int ex = x + s + i * 6 * s;
            op1f_paint_box(canvas, ex, ey, 4 * s, s + h, BLACK);
            op1f_paint_box(canvas, ex + h, ey + h, s, h, MID);
        }
    } else {
        for (int i = 0; i < 2; ++i) {
            const int ex = x + (i ? 9 : 2) * s + pose.look * h;
            if (pose.eyes == SHUT) op1f_paint_box(canvas, ex - h, ey + s, 2 * s, h, BLACK);
            else if (pose.eyes == HAPPY) {
                op1f_paint_box(canvas, ex - s, ey + h, s, h, BLACK);
                op1f_paint_box(canvas, ex + s, ey + h, s, h, BLACK);
                op1f_paint_box(canvas, ex - h, ey + s, 2 * s - h, h, BLACK);
            } else if (pose.eyes == BOLTS) {
                op1f_paint_box(canvas, ex + h, ey - h, h, h, WHITE);
                op1f_paint_box(canvas, ex, ey, s, h, WHITE);
                op1f_paint_box(canvas, ex - h, ey + h, 2 * s, h, WHITE);
                op1f_paint_box(canvas, ex, ey + s, s, h, WHITE);
                op1f_paint_box(canvas, ex, ey + s + h, h, h, WHITE);
            } else op1f_paint_box(canvas, ex, ey, s, 2 * s, BLACK);
        }
    }
    if (pose.phones) {
        op1f_paint_box(canvas, x + 2 * s, y - 2 * s, 8 * s, h, GREY);
        for (int i = 0; i < 2; ++i) {
            op1f_paint_box(canvas, x + (i ? 10 : 1) * s, y - s - h, s, h, GREY);
            op1f_paint_box(canvas, x + (i ? 11 : 0) * s, y - s, s, s, GREY);
            op1f_paint_box(canvas, i ? x + 12 * s : x - s, y + h, s, 3 * s, BLUE);
            op1f_paint_box(canvas, i ? x + 13 * s : x - s - h, y + s, h, 2 * s, LIGHT_BLUE);
        }
    }
}

// ---------------------------------------------------------------- the page's furniture

// The engine's name, and at the right a small note and what is playing (or that shift is held, or the engine is off).
inline void header(void* canvas, const char* name, const char* tag, bool shift, bool off) {
    op1f_paint_text(canvas, 16, 8, name, WHITE, 2);
    const char* t = off ? "switched off" : shift ? "shift" : tag;
    const int left = 464 - screen::width(t, 1);
    op1f_paint_text(canvas, left, 12, t, off ? RED : GREY, 1);
    op1f_paint_box(canvas, left - 12, 10, 4, 2, ORANGE);
    op1f_paint_box(canvas, left - 12, 12, 2, 8, ORANGE);
    op1f_paint_box(canvas, left - 16, 16, 6, 4, ORANGE);
}

// One knob's slot along the bottom: its name, a bar as far along as the value (0 to 1024), and the value.
inline void slot(void* canvas, u32 i, const char* name, int fraction, const char* value) {
    const int x = 16 + 116 * (int)i, w = (clamp(fraction, 0, 1024) * 100) >> 10;
    op1f_paint_text(canvas, x, 166, name, GREY, 1);
    op1f_paint_box(canvas, x, 178, 100, 4, FAINT);
    if (w > 0) op1f_paint_box(canvas, x, 178, w, 4, screen::KNOB[i & 3u]);
    op1f_paint_text(canvas, x, 190, value, LIGHT, 2);
}
}
