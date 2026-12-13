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
// The page: the model's name, large, and a trace of the sound as it plays.
#define MACROOSC_DELAY_SLOTS 1
#include "build_r6e_card.h"
#include "port.h"
#include "screen.h"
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

static volatile u32 newest_owner;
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
    if (owner == newest_owner)
        for (u32 i = 0; i < (u32)HALF; ++i) scope[i] = m->half[i];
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
static struct { u32 stood, refusal_said, twice; } page;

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

static void paint(void* canvas, u32 shift, u32 where, u32 how) {
    int value[VALUES];
    for (u32 i = 0; i < (u32)VALUES; ++i) {
        value[i] = 0;
        if (op1f_param_heard(&op1f_card_macroosc, ASK, where, i, &value[i]) != 0) value[i] = 0;
    }
    const int m = model_of(value[MODEL]);
    const char* name = MODEL_NAMES[m];
    op1f_paint_text(canvas, 240 - screen::width(name, 6) / 2, 40, name, screen::WHITE, 6);
    screen::Text count;
    count.put("model ").put(m + 1).put(" of 47");
    op1f_paint_text(canvas, 240 - screen::width(count.s, 1) / 2, 92, count.s, screen::GREY, 1);
    // The trace: the newest note's last block across 40..440, its loudest swing scaled to 18 px.
    i32 peak = 1;
    for (u32 i = 0; i < (u32)HALF; ++i) {
        const i32 a = scope[i] < 0 ? -scope[i] : scope[i];
        if (a > peak) peak = a;
    }
    u32 shift_by = 0;
    while ((peak >> shift_by) > 18 && shift_by < 31) ++shift_by;
    int px = 40, py = 128 - (int)(scope[0] >> shift_by);
    for (u32 i = 1; i < (u32)HALF; ++i) {
        const int x = 40 + (((int)i * 26006) >> 12), y = 128 - (int)(scope[i] >> shift_by);
        op1f_paint_line(canvas, px, py, x, y, 2, screen::OCHRE);
        px = x;
        py = y;
    }
    screen::header(canvas, "macro osc", shift != 0, (how & (u32)OP1F_SHOWN_OFF) != 0);
    const u32 first = shift ? 4u : 0u;
    for (u32 k = 0; k < 4u; ++k) {
        screen::Text t;
        int fraction = 0;
        value_text(first + k, value[first + k], t, fraction);
        screen::slot(canvas, k, NAMES[first + k], fraction, t.s);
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
    if (now->page == &op1f_card_macroosc && now->canvas != 0 && (how & (u32)OP1F_SHOWN_UP)) paint(now->canvas, now->shift, where, how);
}
