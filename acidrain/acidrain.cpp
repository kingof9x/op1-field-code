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
// The page: Clawd in the rain under a smiley umbrella. Each note makes it hop and sends a ring out over the water:
// cutoff sets the rings' spacing, reso how many, decay how long they last. Dew thickens the rain, env mod slants it,
// and an accented note strikes lightning.
#include "build_r6e_card.h"
#include "port.h"
#include "clawd.h"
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

struct Ripple { int x; u32 born, accent; };
enum { RIPPLES = 6 };
static Ripple ripples[RIPPLES];
static u32 ripple_next, note_at, bolt_until, seed = 0x2545f491u;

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

struct Clouds {                                              // a bank of cloud drifting along the top
    int drift;
    bool lit;
    int operator()(int x, int y) const {
        if (x > 176 && x < 304) return 0;
        const int u = x + drift;
        const int deep = 12 + ((10 * clawd::sine(u * 312) + 7 * clawd::sine(u * 790 + 19661) + 3 * clawd::sine(u * 1771)) >> 14);
        const int k = (deep - (y - 28)) * 12;
        return clawd::clamp(lit ? k : (k * 13) >> 4, 0, 256);
    }
};

// The umbrella's dome, half its width a row of three pixels.
static const unsigned char DOME[10] = {15, 27, 36, 42, 45, 48, 51, 54, 54, 54};

static void umbrella(void* canvas, int x, int y) {
    using namespace clawd;
    for (int r = 0; r < 10; ++r) op1f_paint_box(canvas, x - DOME[r], y - 30 + r * 3, 2 * DOME[r], 3, ACID);
    for (int i = 0; i < 5; ++i) op1f_paint_box(canvas, x - 54 + i * 24, y, 12, 3, ACID);
    op1f_paint_box(canvas, x - 1, y - 36, 3, 6, LIGHT);
    op1f_paint_box(canvas, x - 12, y - 24, 6, 9, BLACK);
    op1f_paint_box(canvas, x + 6, y - 24, 6, 9, BLACK);
    for (int side = 0; side < 2; ++side) {                     // the smile
        op1f_paint_box(canvas, side ? x + 18 : x - 21, y - 15, 3, 3, BLACK);
        op1f_paint_box(canvas, side ? x + 15 : x - 18, y - 12, 3, 3, BLACK);
        op1f_paint_box(canvas, side ? x + 12 : x - 15, y - 9, 3, 3, BLACK);
    }
    op1f_paint_box(canvas, x - 12, y - 6, 24, 3, BLACK);
}

static void paint(void* canvas, u32 ms, u32 shift, u32 where, u32 how) {
    using namespace clawd;
    int value[VALUES];
    for (u32 i = 0; i < (u32)VALUES; ++i) {
        value[i] = 0;
        if (op1f_param_heard(&op1f_card_acidrain, ASK, where, i, &value[i]) != 0) value[i] = 0;
    }
    // New notes: a ring in the water each, and lightning for an accent. More than the lane holds were not seen: let go.
    const u32 count = notes_count;
    if (count - page.seen_notes > 16u) page.seen_notes = count - 16u;
    while (page.seen_notes != count) {
        const u32 lane = notes_lane[page.seen_notes & 15u];
        Ripple& r = ripples[ripple_next];
        ripple_next = ripple_next + 1u >= (u32)RIPPLES ? 0u : ripple_next + 1u;
        r.x = 50 + (int)((random_next() >> 16) * 380u >> 16);
        r.born = ms;
        r.accent = lane & acidrain::lane_accent;
        note_at = ms;
        if (r.accent) bolt_until = ms + 220u;
        ++page.seen_notes;
    }
    const bool struck = (int)(bolt_until - ms) > 0;
    Clouds clouds = {(int)((ms * 3u) >> 8) & 0xffff, struck};
    halftone(canvas, 28, 68, clouds);

    // Rain and water, on one grid: dew thickens the rain, env mod slants it.
    static const unsigned INKS[Field::COLOURS] = {GREY, MID, DIM, LIGHT, BLUE, LIGHT_BLUE};
    field.clear();
    const int thick = 33 + ((value[DEW] * 146) >> 15);
    const bool slant = value[ENVMOD] > 16384;
    for (int c = 0; c < 78; ++c)
        for (int r = 0; r < 13; ++r) {
            const int column = slant ? c + r : c;
            if (scatter(column, 7) > thick) continue;
            const u32 fall = ((ms & 0xfffffu) * (655u + (u32)scatter(column, 3) * 2u)) >> 16;
            const u32 q = ((u32)r - fall + (u32)scatter(column, 1) * 2u) & 31u;
            if (q > 2u) continue;
            const int off = c > 39 ? c - 39 : 39 - c;
            if (off < 10 && r > (off < 6 ? 0 : 2)) continue;   // dry under the umbrella
            field.put(c, r, slant ? '/' : '|', struck ? 3 : (int)q);
        }
    for (int r = 0; r < 4; ++r)
        for (int c = 0; c < 78; ++c) {
            const int go = (int)spin(ms, 6453);
            const int w = sine(c * 3277 + (r & 1 ? go : -go) + r * 19661) + sine(c * 8520 - (int)spin(ms, 8830) + r * 45875);
            if (w > 5734) field.put(c, 13 + r, w > 21299 ? '~' : w > 13107 ? '-' : '.', 2);
        }
    field.paint(canvas, 6, 26, INKS);

    // The rings: cutoff sets their spacing, reso how many, decay how long they last.
    const int life = 300 + ((across(DECAY_MS, value[DECAY]) * 9) >> 4);
    const int gap = 25 - ((value[CUTOFF] * 18) >> 15), rings = 1 + ((value[RESO] * 4) >> 15);
    for (u32 i = 0; i < (u32)RIPPLES; ++i) {
        const Ripple& r = ripples[i];
        if (!r.born) continue;
        const u32 age = ms - r.born;
        if (age >= (u32)life) continue;
        const int left = life - (int)age;                      // of `life`
        const char* mark = left * 10 > life * 7 ? "o" : left * 20 > life * 7 ? "*" : ".";
        const unsigned ink = r.accent ? RED : left * 5 > life * 3 ? LIGHT_BLUE : BLUE;
        for (int k = 0; k < rings; ++k) {
            const int radius = (((int)age * 18) >> 8) - k * gap;
            if (radius < 3) break;
            const int turn = radius < 12 ? 8192 : radius < 24 ? 4096 : 2521;   // 8, 16 or 26 marks round
            for (int a = 0; a < 65536 - (turn >> 1); a += turn) {
                const int y = 142 + ((sine(a) * radius * 17) >> 20);
                if (y > 125 && y < 154) op1f_paint_text(canvas, r.x + ((cosine(a) * radius) >> 14) - 2, y - 3, mark, ink, 1);
            }
        }
    }

    // Clawd under the umbrella, a small jump for each note; the umbrella follows a moment later.
    const u32 since = note_at ? ms - note_at : 1500u + (ms & 0xffffffu);
    Pose pose, before;
    pose.left = pose.right = before.left = before.right = NO_ARM;
    const int up = jump(pose, since, struck ? 9 : 5, 6, 70, 90), up_before = jump(before, since < 45u ? 9999u : since - 45u, struck ? 9 : 5, 6, 70, 90);
    idle(pose, since, 6);
    pose.left = pose.right = 0;
    pose.eyes = struck ? BOLTS : blink(ms) ? SHUT : OPEN;
    body(canvas, 204, 70 - up, 6, pose);
    const int hold = 70 - up - pose.lift + pose.tilt, over = 55 - up_before - before.lift - (pose.lift >> 1), x = 243 + pose.sway;
    op1f_paint_box(canvas, x + 41, over - 9, 3, hold + 30 - over + 9, LIGHT);
    op1f_paint_box(canvas, x + 35, hold + 30, 9, 3, LIGHT);
    umbrella(canvas, x, over);
    op1f_paint_box(canvas, 201, 130, 78, 3, BLACK);
    op1f_paint_text(canvas, 201, 129, "~ ~ ~ ~ ~ ~ ~", BLUE, 1);
    op1f_paint_text(canvas, 207, 129, "~ ~ ~ ~ ~ ~", LIGHT_BLUE, 1);
    if (struck) {
        int from = scatter(bolt_until, 0) < 128 ? 90 : 380;
        for (int i = 0; i < 5; ++i) {
            const int to = from + (i & 1 ? 14 : -12);
            op1f_paint_line(canvas, from, 26 + i * 16, to, 42 + i * 16, 3, WHITE);
            from = to;
        }
    }
    clawd::header(canvas, "acid rain", "tb-303", shift != 0, (how & (u32)OP1F_SHOWN_OFF) != 0);
    const u32 first = shift ? 4u : 0u;
    for (u32 k = 0; k < 4u; ++k) {
        screen::Text t;
        int fraction = 0;
        value_text(first + k, value[first + k], t, fraction);
        clawd::slot(canvas, k, NAMES[first + k], fraction, t.s);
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
