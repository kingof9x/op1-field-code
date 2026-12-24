// Macro Osc for the OP-1 Field: a synth engine for open-field (level 9, OS 1.7.3), in the unit's engine list (shift
// and T1 on a synth sound).
//
// The sound is Open-XY's Macro Osc (etcetc000/open-xy-core-machines, machines/macroosc at v1.10.0, MIT): Mutable
// Instruments Braids' 47 synthesis models (MIT, Emilie Gillet), with linear FM, bit and rate reduction and drift.
// Its source lies in machine/ as it was made for the OP-XY, with one change (machine/core.h: the delay-line pool can
// be sized, and here each voice keeps a pool of one slot in its own working memory). It runs at the OP-XY's rate,
// 64 frames at 44.1 kHz a block, and common/port.h brings each block up to the OP-1's 128 frames at 88.2 kHz.
//
// Values: knobs model, timbre, color, fm depth; with shift fm ratio, bits, rate, drift.
//
// The page: the model's name, large, and Clawd in two braids that the knobs shape and the sound moves.
#define MACROOSC_DELAY_SLOTS 1
#include "build_r6e_card.h"
#include "port.h"
#include "clawd.h"
#include "machine/engine.cpp"

typedef unsigned u32;
using opxy::i32;

extern "C" const Op1fCard op1f_card_macroosc OP1F_NAMED("op1f_card_macroosc");
extern "C" int op1f_extra_engine_twice(const Op1fCard* card, const char* name) OP1F_NAMED("op1f_extra_engine_twice") __attribute__((weak));

enum { VALUES = 8, FRAMES = 128, HALF = 64, ASK = 0, FRAME_LEVEL_4 = 40, BLOCK_LEVEL_9 = 52, MODELS = 47 };
// The OP-1's order (blue, ochre, grey, red; then with shift) and the place of each in Macro Osc's own eight.
enum { MODEL, TIMBRE, COLOR, FM_DEPTH, FM_RATIO, BITS, RATE, DRIFT };
static const unsigned char MACHINE_PLACE[VALUES] = {0, 1, 2, 4, 3, 5, 6, 7};

struct VoiceMemory {
    macroosc::Voice voice;
    macroosc::Shared shared;      // this voice's one delay-line slot
    port::Up2 up;
    u32 begun;
    i32 half[HALF];
};

static volatile u32 newest_owner, heard, begins;   // blocks of the newest note, and notes begun, for the page
static i32 scope[HALF];            // the newest note's last block, for the page

static void to_q31(const int* value, i32* q) {
    for (u32 i = 0; i < (u32)VALUES; ++i) {
        const int v = value[i];
        i32 x;
        if (i == MODEL) {
            const int m = v < 0 ? 0 : v >= MODELS ? MODELS - 1 : v;
            x = (i32)(m * 697 + 348) << 16;           // the middle of model m's share of the knob: Macro Osc picks m
        } else {
            x = port::q31_of(v);
        }
        q[MACHINE_PLACE[i]] = x;
    }
}

extern "C" void macroosc_render(const Op1fVoiceBlock* now) OP1F_NAMED("macroosc_render");
extern "C" void macroosc_render(const Op1fVoiceBlock* now) {
    int* out = now->out;
    VoiceMemory* m = (VoiceMemory*)now->state;
    if (now->bytes < (u32)BLOCK_LEVEL_9 || m == 0) {
        for (u32 k = 0; k < (u32)FRAMES; ++k) out[k] = 0;
        return;
    }
    const u32 owner = now->slot * 8u + now->voice + 1u;
    if (now->events & (u32)OP1F_VOICE_FRESH) {
        for (u32 i = 0; i < 7; ++i) m->up.history[i] = 0;
        macroosc::initialize(m->voice, m->shared, owner);
        m->begun = 0;
    }
    if (now->events & (u32)OP1F_VOICE_BEGINS) {
        macroosc::start(m->voice, m->shared, owner);
        m->begun = 1;
        newest_owner = owner;
        begins = begins + 1u;
    }
    if (!m->begun) {
        for (u32 k = 0; k < (u32)FRAMES; ++k) out[k] = 0;
        return;
    }
    i32 q[VALUES];
    to_q31(now->values, q);
    u32 step = now->step;
    if (step > 0x7fffffffu) step = 0x7fffffffu;
    opxy::u32 pitch[HALF];
    for (u32 i = 0; i < (u32)HALF; ++i) pitch[i] = step << 1;   // the same frequency at half the rate
    macroosc::render(m->voice, m->shared, owner, m->half, q, pitch);
    if (owner == newest_owner) {
        for (u32 i = 0; i < (u32)HALF; ++i) scope[i] = m->half[i];
        heard = heard + 1u;
    }
    i32 doubled[FRAMES];
    port::up2(m->up, m->half, doubled);
    for (u32 k = 0; k < (u32)FRAMES; ++k) out[k] = (int)doubled[k];
}

extern "C" void macroosc_reset(unsigned slot, unsigned voice, void* state) OP1F_NAMED("macroosc_reset");
extern "C" void macroosc_reset(unsigned slot, unsigned voice, void* state) {
    (void)slot;
    (void)voice;
    if (state == 0) return;
    u32* words = (u32*)state;
    for (u32 i = 0; i < (u32)(sizeof(VoiceMemory) / 4u); ++i) words[i] = 0;
}

// ---------------------------------------------------------------- the page

static volatile u32 shown_where, shown_how;
static struct { u32 stood, refusal_said, twice, heard, heard_at, begins, begun_at; int loud; } page;

extern "C" void macroosc_shown(unsigned where, unsigned how) OP1F_NAMED("macroosc_shown");
extern "C" void macroosc_shown(unsigned where, unsigned how) {
    shown_where = where;
    shown_how = how;
}

static const char MODEL_NAMES[MODELS][5] = {"csaw", "mrph", "swsq", "fold", "buzz", "sqsb", "swsb", "sqsy", "swsy", "saw3", "sqr3",
                                            "tri3", "sin3", "ring", "swrm", "comb", "toy*", "zlpf", "zpkf", "zbpf", "zhpf", "vosm",
                                            "vowl", "vfof", "harm", "fm", "fbfm", "wtfm", "pluk", "bowd", "blow", "flut", "bell",
                                            "drum", "kick", "cymb", "snar", "wtbl", "wmap", "wlin", "wtx4", "nois", "twnq", "clkn",
                                            "clou", "prtc", "qpsk"};
static const char* const NAMES[VALUES] = {"model", "timbre", "color", "fm depth", "fm ratio", "bits", "rate", "drift"};
static const unsigned char RATIO_HALVES[12] = {1, 2, 3, 4, 5, 6, 7, 8, 10, 12, 14, 16};

static int model_of(int v) { return v < 0 ? 0 : v >= MODELS ? MODELS - 1 : v; }

static void value_text(u32 i, int v, screen::Text& t, int& fraction) {
    if (v < 0) v = 0;
    fraction = v >> 5;
    switch (i) {
        case MODEL: {
            const int m = model_of(v);
            t.put(MODEL_NAMES[m]);
            fraction = (m * 22) + 11;                        // 1024 / 47 a model
            break;
        }
        case FM_RATIO: {                                     // as Macro Osc reads it: 0.5 to 8, between its anchors
            const u32 position = (u32)v * 11u, index = position >> 15;
            const u32 halves = index >= 11u ? 16u : RATIO_HALVES[index];
            t.put("x").fixed((int)halves * 5, 1);           // halves / 2, in tenths
            break;
        }
        case BITS: t.put((int)macroosc::BitsFromParameter(port::q31_of(v))).put(" bit"); break;
        case RATE: t.fixed((int)((macroosc::RateStepQ16(port::q31_of(v)) * 441u) >> 16), 1).put(" khz"); break;
        default: t.put((v * 100 + 16384) >> 15).put("%"); break;
    }
}

struct Hills {
    static int ridge(int x, int tall, int step, int from) {
        return (tall * (9011 + ((4915 * sine(x * step + from)) >> 14) + ((2458 * sine(((x * step * 11) >> 2) + from * 3)) >> 14))) >> 14;
    }
    static int sine(int turn) { return clawd::sine(turn); }
    int operator()(int x, int y) const { return y > 158 - ridge(x, 26, 468, 36045) ? 192 : y > 158 - ridge(x, 46, 285, 6554) ? 77 : 0; }
};

// Two braids of three strands run out from Clawd's head, drawn in cells of three pixels: 56 along, 28 down.
enum { ALONG = 56, DOWN = 28 };
static unsigned char braid[DOWN][ALONG];                     // 0 nothing, 1 an edge, 2 to 4 a strand, 5 to 7 its underside

// timbre opens the braids, color twists them, fm shakes them (its ratio how finely), drift bends them slowly, bits and
// rate step them, and the sound's own level keeps them moving.
static void plait(const int* value, u32 ms, int loud) {
    using namespace clawd;
    for (u32 r = 0; r < (u32)DOWN; ++r)
        for (u32 c = 0; c < (u32)ALONG; ++c) braid[r][c] = 0;
    const int open = 6 * 16 + ((value[TIMBRE] * 320) >> 15), twist = 307 + ((value[COLOR] * 870) >> 15);
    const int fine = 256 + ((value[FM_RATIO] * 2048) >> 15), shake = value[FM_DEPTH] >> 1, bend = (value[DRIFT] * 22938) >> 15;
    const int hold = 1 + (((32767 - value[RATE]) * 5 + 16384) >> 15);                 // cells a step along
    int rise = ((32767 - value[BITS]) * 14 + 16384) >> 15;                            // pixels a step up
    if (rise < 3) rise = 3;
    const u32 over = clawd::udiv(65536u, (u32)rise) + 1u;
    const int live = 115 + ((141 * loud) >> 15);
    int held = 0, count = 0;
    for (int c = 0; c < ALONG; ++c) {
        if (count == 0) held = c;
        if (++count >= hold) count = 0;
        const int f = held * 1170;                                                   // 0 to 65536 along the braid
        const int turn = ((f * twist) >> 8) - spin(ms, 6453) + ((sine(((f * fine) >> 8) - spin(ms, 18641)) * shake) >> 13)
                       + ((sine(((f * 589) >> 8) + spin(ms, 9869)) * bend) >> 14);
        int wide = 92 + ((f * 6) >> 8);                                              // it opens from the head, Q8
        if (wide > 256) wide = 256;
        wide = (wide * (256 - ((f * 90) >> 16))) >> 8;
        const int swing = (((open * wide) >> 8) * live) >> 8;                         // Q4 pixels
        int y[3], z[3];
        for (int i = 0; i < 3; ++i) {
            const int at = turn + i * 21845;
            const int raw = ((sine(at) * swing) >> 18) + ((f * 8) >> 16) + 42 + (rise >> 1);
            y[i] = (int)(((u32)raw * over) >> 16) * rise;
            z[i] = sine(2 * at + 16384);
        }
        int order[3] = {0, 1, 2};                                                    // the furthest first
        for (int pass = 0; pass < 2; ++pass)
            for (int i = 0; i < 2; ++i)
                if (z[order[i]] > z[order[i + 1]]) { const int o = order[i]; order[i] = order[i + 1]; order[i + 1] = o; }
        for (int k = 0; k < 3; ++k) {
            const int i = order[k], top = ((y[i] * 171) >> 9) - 2;                    // y / 3
            for (int r = 0; r < 5; ++r) {
                if (top + r < 0 || top + r >= DOWN) continue;
                braid[top + r][c] = (unsigned char)(r == 0 || r == 4 ? 1 : r == 3 ? 5 + i : 2 + i);
            }
        }
    }
}

static void paint(void* canvas, u32 ms, u32 shift, u32 where, u32 how) {
    using namespace clawd;
    int value[VALUES];
    for (u32 i = 0; i < (u32)VALUES; ++i) {
        value[i] = 0;
        if (op1f_param_heard(&op1f_card_macroosc, ASK, where, i, &value[i]) != 0) value[i] = 0;
        if (value[i] < 0) value[i] = 0;
    }
    if (heard != page.heard) { page.heard = heard; page.heard_at = ms; }
    if (begins != page.begins) { page.begins = begins; page.begun_at = ms; }
    int peak = 0;
    if (page.heard_at && ms - page.heard_at < 120u)
        for (u32 i = 0; i < (u32)HALF; ++i) {
            const int s = (int)(scope[i] >> 14), a = s < 0 ? -s : s;                   // four times the level, Q15
            if (a > peak) peak = a;
        }
    if (peak > 32767) peak = 32767;
    page.loud += (peak - page.loud) >> (peak > page.loud ? 1 : 3);
    const u32 since = page.begun_at ? ms - page.begun_at : 9999u;
    // Each note makes Clawd spring off its crouch and lean the other way, back upright as the note goes on; the braids go
    // with its head and the bows at their ends follow later.
    Pose pose, before;
    pose.left = pose.right = before.left = before.right = NO_ARM;
    const int up = jump(pose, since, 5, 6, 80, 110), up_before = jump(before, since < 60u ? 9999u : since - 60u, 5, 6, 80, 110);
    if (since < 700u) {
        const int far = since < 200u ? slowing(((int)since * 327) >> 8) : 256 - slowing(((int)(since - 200u) * 131) >> 8);
        lean(pose, begins & 1u ? far : -far, 6);
    }
    idle(pose, since, 6);
    const int y0 = 84 - up, head = y0 - pose.lift, middle = head + 18, ends = 102 - up_before - before.lift;

    const int m = model_of(value[MODEL]);
    Hills hills;
    halftone(canvas, 112, 158, hills);
    static const unsigned INKS[Field::COLOURS] = {DIM, DIM, DIM, DIM, DIM, DIM};
    field.clear();
    for (u32 i = 0; i < 40u; ++i) {                            // stars
        const int c = (scatter(i, 1) * 76) >> 8, r = (scatter(i, 2) * 10) >> 8, x = 12 + c * 6;
        if ((x > 165 && x < 315) && r < 6) continue;
        field.put(c, r, scatter(i, (ms >> 10) + i) < 64 ? '+' : '.', 0);
    }
    field.paint(canvas, 12, 30, INKS);
    centred(canvas, 240, 30, MODEL_NAMES[m], WHITE, 5);

    plait(value, ms, page.loud);
    static const unsigned short STRAND[8] = {0, 1, (unsigned short)LIGHT_BLUE, (unsigned short)LIGHT_OCHRE, (unsigned short)LIGHT,
                                             (unsigned short)BLUE, (unsigned short)OCHRE, (unsigned short)MID};
    for (int r = 0; r < DOWN; ++r) {
        clear_dots();
        bool any = false;
        for (int c = 0; c < ALONG; ++c) {
            const unsigned short ink = STRAND[braid[r][c]];
            if (!ink) continue;
            any = true;
            for (int k = 0; k < 3; ++k) {
                unsigned short* row = dots.at + k * 480;
                const int right = 280 + c * 3, left = 197 - c * 3;
                row[right] = row[right + 1] = row[right + 2] = ink;
                row[left] = row[left + 1] = row[left + 2] = ink;
            }
        }
        if (any) op1f_paint_block(canvas, 0, middle - 42 + r * 3, 480, 3, dots.at, 480, 0);
    }
    for (int side = -1; side < 2; side += 2) {                 // a bow at each end
        const int x = 240 + side * 214, y = ends + 8;
        op1f_paint_box(canvas, x - 15, y - 9, 9, 18, RED);
        op1f_paint_box(canvas, x + 6, y - 9, 9, 18, RED);
        op1f_paint_box(canvas, x - 6, y - 4, 12, 9, RED);
        op1f_paint_box(canvas, x - 1, y - 1, 3, 3, WHITE);
    }
    pose.eyes = blink(ms) ? SHUT : since < 500u ? HAPPY : OPEN;
    body(canvas, 204, y0, 6, pose);
    const int across = pose.sway;
    op1f_paint_box(canvas, 198 + across, middle - 12 - pose.tilt, 6, 24, RED);
    op1f_paint_box(canvas, 276 + across, middle - 12 + pose.tilt, 6, 24, RED);
    op1f_paint_box(canvas, 180 + across, head + 36 - 2 * pose.tilt, 24, 6, ORANGE);
    op1f_paint_box(canvas, 276 + across, head + 36 + 2 * pose.tilt, 24, 6, ORANGE);

    screen::Text count;
    count.put("model ").put(m + 1).put(" of 47");
    clawd::header(canvas, "macro osc", count.s, shift != 0, (how & (u32)OP1F_SHOWN_OFF) != 0);
    const u32 first = shift ? 4u : 0u;
    for (u32 k = 0; k < 4u; ++k) {
        screen::Text t;
        int fraction = 0;
        value_text(first + k, value[first + k], t, fraction);
        clawd::slot(canvas, k, NAMES[first + k], fraction, t.s);
    }
}

extern "C" void macroosc_frame(const Op1fFrame* now) OP1F_NAMED("macroosc_frame");
extern "C" void macroosc_frame(const Op1fFrame* now) {
    if (now->bytes < (u32)FRAME_LEVEL_4) return;
    if (!page.stood) {
        if (op1f_page_stand_in(&op1f_card_macroosc, ASK, 0)) page.stood = 1;
        else if (!page.refusal_said) {
            page.refusal_said = 1;
            op1f_log(2, "../src/main/macroosc.cpp", 1, "macro osc: the base did not take its page");
        }
    }
    if (!page.twice && &op1f_extra_engine_twice != 0) page.twice = op1f_extra_engine_twice(&op1f_card_macroosc, "macro osc") ? 1u : 0u;
    const u32 how = shown_how, where = shown_where;
    if (now->page == &op1f_card_macroosc && now->canvas != 0 && (how & (u32)OP1F_SHOWN_UP)) paint(now->canvas, now->ms | 1u, now->shift, where, how);
}
