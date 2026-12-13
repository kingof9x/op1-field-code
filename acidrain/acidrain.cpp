// Acid Rain for the OP-1 Field: a synth engine for open-field (level 9, OS 1.7.3), in the unit's engine list
// (shift and T1 on a synth sound).
//
// The sound is Acid Rain by frankoooooooo (github.com/frankoooooooo/acid-rain at 346a0de, MIT): Robin Schmidt's
// Open303 in fixed point, with accent and slide lanes, pH corrosion and the rain. Its DSP lies in vendor/ as it was
// made for the OP-XY, with one change (vendor/engine.cpp: its one divide by shifts, as a pack links no division).
// It runs at the OP-XY's rate, 64 frames at 44.1 kHz a block, and common/port.h brings each block up to the OP-1's
// 128 frames at 88.2 kHz.
//
// Values: knobs cutoff, reso, env mod, decay; with shift accent, slide, pH, dew (Acid Rain's own eight, in its
// order). The unit's own envelope, play mode, effect and LFOs work on it as on any engine; its sounds set the
// unit's play mode to mono with no portamento, as Acid Rain slides by itself.
//
// The page: a smiley on the floor under water. Each note drops in and sends out rings: cutoff sets their spacing,
// reso how many, env mod how bright, decay how long they last. Accented notes turn the eyes to bolts for a moment.
// The dots under the face are the last sixteen notes: red accented, joined where they slid.
#include "build_r6e_card.h"
#include "port.h"
#include "screen.h"
#include "vendor/core.h"
#include "vendor/tables.h"
#include "vendor/engine.cpp"

typedef unsigned u32;
using opxy::i32;

extern "C" const Op1fCard op1f_card_acidrain OP1F_NAMED("op1f_card_acidrain");
extern "C" int op1f_extra_engine_twice(const Op1fCard* card, const char* name) OP1F_NAMED("op1f_extra_engine_twice") __attribute__((weak));

enum { VALUES = 8, FRAMES = 128, HALF = 64, ASK = 0, FRAME_LEVEL_4 = 40, BLOCK_LEVEL_9 = 52 };
enum { CUTOFF, RESO, ENVMOD, DECAY, ACCENT, SLIDE, PH, DEW };

struct VoiceMemory {
    acidrain::Voice voice;
    port::Up2 up;
    u32 owner;
    u32 begun;          // a note began since the voice was handed over
    i32 half[HALF];     // the block at 44.1 kHz
};

// Shared by every voice, as on the OP-XY (README: slide and rain follow one line reliably on one sound).
static acidrain::Shared shared;
static u32 calls, ticker_seen;

// Notes for the page: the audio thread writes, the display thread reads.
static volatile u32 notes_count;
static volatile unsigned char notes_lane[16];

static void to_q31(const int* value, i32* q) {
    for (u32 i = 0; i < (u32)VALUES; ++i)
        q[i] = (i == ACCENT || i == SLIDE) ? port::q31_of_choice(value[i]) : port::q31_of(value[i]);
}

extern "C" void acidrain_render(const Op1fVoiceBlock* now) OP1F_NAMED("acidrain_render");
extern "C" void acidrain_render(const Op1fVoiceBlock* now) {
    int* out = now->out;
    VoiceMemory* m = (VoiceMemory*)now->state;
    if (now->bytes < (u32)BLOCK_LEVEL_9 || m == 0) {
        for (u32 k = 0; k < (u32)FRAMES; ++k) out[k] = 0;
        return;
    }
    const u32 owner = now->slot * 8u + now->voice + 1u;
    if (now->events & (u32)OP1F_VOICE_FRESH) {
        for (u32 i = 0; i < 7; ++i) m->up.history[i] = 0;
        acidrain::initialize(m->voice, shared, owner);
        m->owner = owner;
        m->begun = 0;
    }
    if (now->events & (u32)OP1F_VOICE_BEGINS) {
        acidrain::start(m->voice, shared, owner);
        m->begun = 1;
    }
    if (!m->begun) {
        for (u32 k = 0; k < (u32)FRAMES; ++k) out[k] = 0;
        return;
    }
    // The OP-XY says when a voice is freed; the OP-1 stops calling it. A clock-keeping voice that has not been
    // heard from for two blocks of all six voices hands the clock on.
    ++calls;
    if (shared.ticker == owner) ticker_seen = calls;
    else if (calls - ticker_seen > 12u) shared.ticker = 0;

    i32 q[VALUES];
    to_q31(now->values, q);
    u32 step = now->step;
    if (step > 0x7fffffffu) step = 0x7fffffffu;
    opxy::u32 pitch[HALF];                                 // (opxy's words: long on the unit, int on a PC)
    for (u32 i = 0; i < (u32)HALF; ++i) pitch[i] = step << 1;   // the same frequency at half the rate
    const u32 age = m->voice.age;
    acidrain::render(m->voice, shared, owner, m->half, q, pitch);
    if (shared.ticker == owner) ticker_seen = calls;
    if (age == 0) {
        const u32 n = notes_count;
        notes_lane[n & 15u] = (unsigned char)(m->voice.lane | 128u);
        notes_count = n + 1u;
    }
    i32 doubled[FRAMES];
    port::up2(m->up, m->half, doubled);
    for (u32 k = 0; k < (u32)FRAMES; ++k) out[k] = (int)doubled[k];
}

extern "C" void acidrain_reset(unsigned slot, unsigned voice, void* state) OP1F_NAMED("acidrain_reset");
extern "C" void acidrain_reset(unsigned slot, unsigned voice, void* state) {
    (void)slot;
    (void)voice;
    if (state == 0) return;
    u32* words = (u32*)state;
    for (u32 i = 0; i < (u32)(sizeof(VoiceMemory) / 4u); ++i) words[i] = 0;
}

// ---------------------------------------------------------------- the page

static volatile u32 shown_where, shown_how;
static struct { u32 stood, refusal_said, twice, seen_notes; } page;

struct Ripple { int x, y; u32 born, accent; };
enum { RIPPLES = 6 };
static Ripple ripples[RIPPLES];
static u32 ripple_next, bolt_until, seed = 0x2545f491u;

extern "C" void acidrain_shown(unsigned where, unsigned how) OP1F_NAMED("acidrain_shown");
extern "C" void acidrain_shown(unsigned where, unsigned how) {
    shown_where = where;
    shown_how = how;
}

static const int CUTOFF_HZ[33] = {220, 243, 269, 298, 330, 365, 404, 447, 494, 547, 605, 669, 741, 819, 907, 1003, 1110,
                                  1228, 1359, 1503, 1664, 1841, 2037, 2253, 2493, 2759, 3052, 3377, 3737, 4134, 4574, 5061, 5600};
static const int DECAY_MS[33] = {200, 215, 231, 248, 267, 287, 308, 331, 356, 382, 411, 441, 474, 510, 548, 589, 632,
                                 680, 730, 785, 843, 906, 974, 1047, 1125, 1209, 1299, 1396, 1500, 1612, 1732, 1861, 2000};
static int across(const int (&t)[33], int v) {               // v 0 to 32767
    const int i = v >> 10, f = v & 1023;
    return i >= 32 ? t[32] : t[i] + (((t[i + 1] - t[i]) * f) >> 10);
}
static const char* const CHOICE[3] = {"off", "on", "auto"};
static const char* const NAMES[VALUES] = {"cutoff", "reso", "env mod", "decay", "accent", "slide", "ph", "dew"};

static void value_text(u32 i, int v, screen::Text& t, int& fraction) {
    fraction = v >> 5;
    switch (i) {
        case CUTOFF: {
            const int hz = across(CUTOFF_HZ, v);
            if (hz < 1000) t.put(hz).put(" hz");
            else t.fixed((hz * 41 + 2048) >> 12, 1).put(" khz");   // hz / 100: tenths of a kHz
            break;
        }
        case DECAY: t.fixed((across(DECAY_MS, v) * 3277 + 16384) >> 15, 2).put(" s"); break;   // ms / 10: hundredths of a second
        case ACCENT: case SLIDE: {
            const int c = v < 0 ? 0 : v > 2 ? 2 : v;
            t.put(CHOICE[c]);
            fraction = c * 512;
            break;
        }
        case PH: t.fixed(20 + ((v * 50) >> 15), 1); break;
        default: t.put((v * 100 + 16384) >> 15).put("%"); break;
    }
}

static u32 random_next() {
    seed = seed * 1664525u + 1013904223u;
    return seed;
}

static void bolt(void* canvas, int x, int y) {
    op1f_paint_line(canvas, x + 4, y - 11, x - 3, y + 1, 2, screen::WHITE);
    op1f_paint_line(canvas, x - 3, y + 1, x + 3, y + 1, 2, screen::WHITE);
    op1f_paint_line(canvas, x + 3, y + 1, x - 4, y + 12, 2, screen::WHITE);
}

static void paint(void* canvas, u32 ms, u32 shift, u32 where, u32 how) {
    int value[VALUES];
    for (u32 i = 0; i < (u32)VALUES; ++i) {
        value[i] = 0;
        if (op1f_param_heard(&op1f_card_acidrain, ASK, where, i, &value[i]) != 0) value[i] = 0;
    }
    // New notes: a drop each, and bolt eyes for an accent.
    const u32 count = notes_count;
    while (page.seen_notes != count) {
        const u32 lane = notes_lane[page.seen_notes & 15u];
        Ripple& r = ripples[ripple_next];
        ripple_next = ripple_next + 1u >= (u32)RIPPLES ? 0u : ripple_next + 1u;
        r.x = 60 + (int)((random_next() >> 16) * 360u >> 16);
        r.y = 44 + (int)((random_next() >> 16) * 96u >> 16);
        r.born = ms;
        r.accent = lane & acidrain::lane_accent;
        if (r.accent) bolt_until = ms + 450u;
        ++page.seen_notes;
    }
    // The floor.
    for (int x = 24; x <= 456; x += 24) op1f_paint_line(canvas, x, 34, x, 146, 1, screen::FAINT);
    for (int y = 38; y <= 146; y += 18) op1f_paint_line(canvas, 24, y, 456, y, 1, screen::FAINT);
    // The rings: decay sets how long they last, cutoff their spacing, reso how many, env mod how bright.
    const u32 life = 300u + (u32)(across(DECAY_MS, value[DECAY]) * 3 >> 1);
    const int spacing = 22 - ((value[CUTOFF] * 14) >> 15);
    const int rings = 1 + ((value[RESO] * 3) >> 15);
    const unsigned bright = value[ENVMOD] > 16384 ? screen::BLUE : OP1F_COLOUR(0x2a, 0x44, 0x60);
    for (u32 i = 0; i < (u32)RIPPLES; ++i) {
        const Ripple& r = ripples[i];
        if (!r.born) continue;
        const u32 age = ms - r.born;
        if (age >= life) continue;
        const int grow = (int)(age >> 3);
        for (int k = 0; k < rings; ++k) {
            const int radius = grow - k * spacing;
            if (radius > 2) screen::circle(canvas, r.x, r.y, radius, 1, r.accent ? screen::RED : bright);
        }
    }
    // The face.
    screen::circle(canvas, 240, 88, 50, 2, screen::WHITE);
    if ((int)(bolt_until - ms) > 0) {
        bolt(canvas, 222, 74);
        bolt(canvas, 258, 74);
    } else {
        op1f_paint_line(canvas, 222, 68, 222, 80, 8, screen::WHITE);
        op1f_paint_line(canvas, 258, 68, 258, 80, 8, screen::WHITE);
    }
    static const short SMILE_X[13] = {211,216,221,225,230,235,240,245,250,255,259,264,269}, SMILE_Y[13] = {98,105,110,114,118,119,120,119,118,114,110,105,98};   // a parabola, 22 px deep
    for (int i = 1; i < 13; ++i) op1f_paint_line(canvas, SMILE_X[i - 1], SMILE_Y[i - 1], SMILE_X[i], SMILE_Y[i], 2, screen::WHITE);
    // The lane: the last sixteen notes, oldest on the left.
    const u32 shown = count < 16u ? count : 16u;
    for (u32 k = 0; k < 16u; ++k) {
        const int x = 150 + (int)k * 12;
        if (k >= shown) {
            op1f_paint_box(canvas, x - 1, 155, 3, 3, screen::DIM);
            continue;
        }
        const u32 lane = notes_lane[(count - shown + k) & 15u];
        if ((lane & acidrain::lane_slide) && k) op1f_paint_line(canvas, x - 10, 156, x - 3, 156, 1, screen::GREY);
        op1f_paint_box(canvas, x - 3, 153, 6, 6, (lane & acidrain::lane_accent) ? screen::RED : screen::WHITE);
    }
    // The knobs.
    screen::header(canvas, "acid rain", shift != 0, (how & (u32)OP1F_SHOWN_OFF) != 0);
    const u32 first = shift ? 4u : 0u;
    for (u32 k = 0; k < 4u; ++k) {
        screen::Text t;
        int fraction = 0;
        value_text(first + k, value[first + k], t, fraction);
        screen::slot(canvas, k, NAMES[first + k], fraction, t.s);
    }
}

extern "C" void acidrain_frame(const Op1fFrame* now) OP1F_NAMED("acidrain_frame");
extern "C" void acidrain_frame(const Op1fFrame* now) {
    if (now->bytes < (u32)FRAME_LEVEL_4) return;
    if (!page.stood) {
        if (op1f_page_stand_in(&op1f_card_acidrain, ASK, 0)) page.stood = 1;
        else if (!page.refusal_said) {
            page.refusal_said = 1;
            op1f_log(2, "../src/main/acidrain.cpp", 1, "acid rain: the base did not take its page");
        }
    }
    if (!page.twice && &op1f_extra_engine_twice != 0) page.twice = op1f_extra_engine_twice(&op1f_card_acidrain, "acid rain") ? 1u : 0u;
    const u32 how = shown_how, where = shown_where;
    if (now->page == &op1f_card_acidrain && now->canvas != 0 && (how & (u32)OP1F_SHOWN_UP))
        paint(now->canvas, now->ms | 1u, now->shift, where, how);
}
