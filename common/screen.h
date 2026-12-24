// The basic engine page every engine here shares (MIT, this repository): the engine's name at the top, a picture
// of its own in the middle, and the four knob values along the bottom in the OP-1 Field's knob colours: blue,
// ochre, grey, red. While shift is held, the four slots show the values shift and the knobs turn.
#pragma once
#ifndef OP1F_COLOUR            // a sequencer brings its own level's header first
#include "build_r6e_card.h"
#endif

namespace screen {
typedef unsigned u32;
const unsigned BLUE = OP1F_COLOUR(0x3c, 0x60, 0x87), OCHRE = OP1F_COLOUR(0x8a, 0x65, 0x3c),
               GREY = OP1F_COLOUR(0xa2, 0xa4, 0xa6), RED = OP1F_COLOUR(0xe5, 0x28, 0x17),
               WHITE = OP1F_COLOUR(0xff, 0xff, 0xff), DIM = OP1F_COLOUR(0x37, 0x3d, 0x42),
               FAINT = OP1F_COLOUR(0x1c, 0x1c, 0x1c), DARK = OP1F_COLOUR(0x26, 0x26, 0x26);
const unsigned KNOB[4] = {BLUE, OCHRE, GREY, RED};

// sin(2 pi i / 32), Q14.
const int SINE[33] = {0, 3196, 6270, 9102, 11585, 13623, 15137, 16069, 16384, 16069, 15137, 13623, 11585, 9102, 6270,
                      3196, 0, -3196, -6270, -9102, -11585, -13623, -15137, -16069, -16384, -16069, -15137, -13623,
                      -11585, -9102, -6270, -3196, 0};
inline int sine(int i) { return SINE[i & 31]; }
inline int cosine(int i) { return SINE[(i + 8) & 31]; }

inline void circle(void* canvas, int cx, int cy, int r, int width, unsigned colour) {
    if (r <= 0) return;
    int px = cx + r, py = cy;
    for (int i = 1; i <= 32; ++i) {
        const int x = cx + ((r * cosine(i)) >> 14), y = cy + ((r * sine(i)) >> 14);
        op1f_paint_line(canvas, px, py, x, y, width, colour);
        px = x;
        py = y;
    }
}

// Text: writers that need no division.
struct Text {
    char s[24];
    u32 n;
    Text() : n(0) { s[0] = 0; }
    Text& put(const char* t) {
        while (*t && n < 23) s[n++] = *t++;
        s[n] = 0;
        return *this;
    }
    Text& put(int v) {
        if (v < 0) { put("-"); v = -v; }
        char d[12];
        u32 k = 0, u = (u32)v;
        do {
            u32 tens = 0;
            while (u >= 10u) { u -= 10u; ++tens; }
            d[k++] = (char)('0' + u);
            u = tens;
        } while (u && k < 11);
        while (k && n < 23) s[n++] = d[--k];
        s[n] = 0;
        return *this;
    }
    // v hundredths as "1.23", or tenths as "1.2" with places 1.
    Text& fixed(int v, int places) {
        if (v < 0) { put("-"); v = -v; }
        const int unit = places == 1 ? 10 : 100;
        int whole = 0;
        while (v >= unit) { v -= unit; ++whole; }
        put(whole).put(".");
        if (places == 2 && v < 10) put("0");
        return put(v);
    }
};

inline int width(const char* t, int scale) {
    int n = 0;
    while (t[n]) ++n;
    return n ? (6 * n - 1) * scale : 0;
}

// The engine's name, top left, and "shift" top right while it is held.
inline void header(void* canvas, const char* name, bool shift, bool off) {
    op1f_paint_text(canvas, 16, 10, name, WHITE, 2);
    if (off) op1f_paint_text(canvas, 464 - width("switched off", 1), 14, "switched off", RED, 1);
    else if (shift) op1f_paint_text(canvas, 464 - width("shift", 1), 14, "shift", GREY, 1);
}

// One knob's slot along the bottom: its name, a bar as far along as the value (0 to 1024), and the value.
inline void slot(void* canvas, unsigned i, const char* name, int fraction, const char* value) {
    const int x = 16 + 116 * (int)i;
    op1f_paint_text(canvas, x, 164, name, WHITE, 1);
    op1f_paint_box(canvas, x, 176, 100, 6, DARK);
    if (fraction < 0) fraction = 0;
    if (fraction > 1024) fraction = 1024;
    const int w = (fraction * 100) >> 10;
    if (w > 0) op1f_paint_box(canvas, x, 176, w, 6, KNOB[i & 3u]);
    op1f_paint_text(canvas, x, 190, value, GREY, 2);
}
}
