// spew for the OP-1 Field: an effect in the unit's own lists of effects (a sound's, shift and T3, and the master's
// on the mixer), through level 8 of open-field's base. It changes no place of the firmware and names no address of
// it. MIT, this repository.
//
// A short feedback delay, its two sides feeding each other, soft-clipped inside the loop. On every step of the
// tempo its time jumps, with no fade, to one drawn at random: a few milliseconds (a metallic ring) or a 32nd or
// 16th note (a stutter in time). After the punch-in effect of the same name in Callum's ACD-TRP app.
//
//   chaos     the blue knob: how often a step draws a ring instead of a stutter (20 to 80 in a hundred), and the
//             ring's pitch (its 6, 11 and 15 ms times 0.55 to 1.45). 50 when picked
//   feedback  the second knob: 0.45 to 0.88 round the loop. 55
//   rate      the third knob: the step: 1/8, 1/16 or 1/32 of the tempo. 1/16
//   mix       the red knob: 0 the sound as it came (bit for bit). At 100 the dry sound ducks to 58 hundredths and
//             the effect comes in at 85, as in the app. 100
// The effect's own key is the punch-in: switched on (T3 on its page) the input opens over 18 ms; switched off it
// closes over 65 ms, the feedback drops to 0.42, the dry sound is whole again and what is in the loop rings out.
// Once that is silent the effect does nothing.
//
// What differs from the app: the stutters are exactly a 32nd and a 16th (there chaos scaled them too, so they left
// the beat); the unit hands an effect the tempo but not where the beat is, so the steps are counted from the
// moment the effect is switched on, which steps at once; the key latches (the base has no held-key effect).
// The sound is fxcore.h's spew. Working memory: 128 KiB a place.
// On the audio thread: no allocation, no file, no call, nothing divided, no 64-bit product.
#include "build_r6e_card.h"
#include "fx.h"

using namespace clawd;

enum { ASK = 0, VALUES = 4 };
enum { CHAOS = 0, FEEDBACK = 1, RATE = 2, MIX = 3 };
enum { STATE_BYTES = 131072, HEAD_BYTES = 256, LINE = (STATE_BYTES - HEAD_BYTES) / 4 };
static_assert(sizeof(fxc_spew) <= HEAD_BYTES && (int)LINE > (int)FXC_SPEW_LONGEST, "the head fits, and the lines hold the longest stutter");
static const unsigned char STEP_TICKS[3] = {48, 24, 12};
static const char STEP_NAME[3][6] = {"1/8", "1/16", "1/32"};

extern "C" const Op1fCard op1f_card_spew OP1F_NAMED("op1f_card_spew");

static fx::Scratch scratch;
static fx::Seen seen;

extern "C" void spew_process(const Op1fEffectBlock* now) OP1F_NAMED("spew_process");
extern "C" void spew_process(const Op1fEffectBlock* now) {
    if (now->bytes < (u32)fx::BLOCK_LEVEL_8 || now->state == 0) return;
    fxc_spew* spew = (fxc_spew*)now->state;
    short* lines = (short*)now->state + HEAD_BYTES / 2;
    if (now->fresh) fxc_spew_start(spew, lines, lines + LINE, LINE);
    const u32 on = now->on;
    if (!on && fxc_spew_silent(spew)) { spew->was_on = 0; return; }
    const int* v = now->values;
    const int chaos = fx::q15(fx::held(v[CHAOS], 0, 100)), feedback = fx::q15(fx::held(v[FEEDBACK], 0, 100));
    const u32 mix = fx::gain(fx::held(v[MIX], 0, 100));
    const u32 frames = now->frames > (u32)fx::FRAMES ? (u32)fx::FRAMES : now->frames;
    int* left = now->left;
    int* right = now->right;
    const u32 loud = fx::take(scratch, left, right, frames);
    fxc_spew_block(spew, scratch.left, scratch.right, scratch.level, frames, fx::tick_q8(now->period), STEP_TICKS[fx::held(v[RATE], 0, 2)],
                   chaos > 32767 ? 32767 : chaos, feedback > 32767 ? 32767 : feedback, (int)on, FXC_STEP_FREE);
    if (mix != 0) {
        const u32 duck = (mix * 27525u) >> 16;            // 0.42 of the mix
        for (u32 i = 0; i < frames; ++i) {
            const u32 keep = (u32)fx::UNITY - ((duck * (u32)scratch.level[i]) >> 15);
            left[i] = fx::add(fx::scaled(left[i], keep), fx::scaled(scratch.left[i] << 16, mix));
            right[i] = fx::add(fx::scaled(right[i], keep), fx::scaled(scratch.right[i] << 16, mix));
        }
    }
    if (now->place == seen.where) {
        if (loud > seen.loud) seen.loud = loud;
        seen.time = spew->time;
        seen.steps = spew->steps;
        seen.held = (u32)spew->level;
    }
}

// ---------------------------------------------------------------- the page, on the display thread

extern "C" void spew_shown(unsigned where, unsigned how) OP1F_NAMED("spew_shown");
extern "C" void spew_shown(unsigned where, unsigned how) {
    seen.where = where;
    seen.how = how;
}

static const char* const NAMES[VALUES] = {"chaos", "feedback", "rate", "mix"};
static struct { fx::Ear ear; u32 stood, steps, stepped; } page;

// Clawd leans back and spews a row of blocks across the screen. Each step of the effect throws a new row: the
// blocks are as far apart as the delay is long (a ring: small blue blocks close together; a stutter: large ochre and
// red ones far apart), as many as the feedback keeps sounding, scattered up and down as far as the chaos. Switched
// off, the row dims and Clawd shuts its eyes.
static void paint(void* canvas, u32 ms, u32 where, u32 how) {
    int value[VALUES];
    for (u32 i = 0; i < (u32)VALUES; ++i) {
        value[i] = 0;
        op1f_param_heard(&op1f_card_spew, ASK, where, i, &value[i]);
    }
    const bool off = (how & (u32)OP1F_SHOWN_OFF) != 0;
    const int chaos = fx::held(value[CHAOS], 0, 100), feedback = fx::held(value[FEEDBACK], 0, 100), rate = fx::held(value[RATE], 0, 2);
    page.ear.listen(seen, ms);
    const u32 steps = seen.steps, time = seen.time ? seen.time : 2756u, level = seen.held;
    if (steps != page.steps) { page.steps = steps; page.stepped = ms; }
    const u32 since = ms - page.stepped;
    const bool ring = time < 1200u, sounding = level > 0u || !off;

    struct Floor { int operator()(int x, int y) const { return y > 150 ? 141 : ((x >> 3) + (y >> 3)) & 1 ? 60 : 0; } } floor;
    halftone(canvas, 140, 158, floor);

    // the row: from Clawd's side to the right edge
    if (sounding) {
        const int apart = ring ? 9 + (int)(time >> 6) : 30 + (int)(time >> 7);          // 12 to 24, or 51 to 73 px
        const int size = ring ? 5 : 16, reach = 4 + ((chaos * 40) >> 7);                 // the scatter up and down, px
        const int most = 2 + ((feedback * (ring ? 22 : 5)) >> 7);
        const int push = since < 80u ? (int)(80u - since) >> 3 : 0;                      // a new row lands with a kick
        for (int k = 0; k < most; ++k) {
            const int x = 142 + k * apart + push;
            if (x + size > 472) break;
            const int y = 92 + (((scatter(steps, (u32)k) - 128) * reach) >> 7) - (size >> 1);
            const int dim = off ? 3 : (int)udiv((u32)k * 4u, (u32)most);
            static const unsigned RING[4] = {WHITE, LIGHT_BLUE, BLUE, DIM}, STUTTER[4] = {LIGHT_OCHRE, RED, OCHRE, DIM};
            op1f_paint_box(canvas, x, clamp(y, 30, 136 - size), size, size, (ring ? RING : STUTTER)[dim]);
            if (!ring && dim < 3) op1f_paint_box(canvas, x + 3, clamp(y, 30, 136 - size) + 3, size - 6, size - 6, BLACK);
        }
    }
    Pose pose;
    pose.eyes = off ? SHUT : BOLTS;
    pose.left = off ? 0 : 2;
    pose.right = NO_ARM;
    if (!off) {
        lean(pose, -140, 6);                                // leaning back from the blast
        if (since < 60u) pose.lift -= 3;
    } else idle(pose, page.ear.since(ms), 6);
    body(canvas, 40, 78, 6, pose);
    if (!off) {                                             // the mouth of it: a horn at Clawd's right side
        const int x = 40 + pose.sway + 72, y = 78 - pose.lift + 14;
        op1f_paint_box(canvas, x, y + 6, 8, 12, GREY);
        op1f_paint_box(canvas, x + 8, y + 2, 8, 20, GREY);
        op1f_paint_box(canvas, x + 16, y - 2, 6, 28, LIGHT);
    }

    screen::Text tag;
    if (ring) tag.put("ring ").fixed((int)((time * 7431u) >> 15), 1).put(" ms");
    else tag.put("stutter ").put(time > 4000u ? "1/16" : "1/32");
    clawd::header(canvas, "spew", tag.s, false, off);
    for (u32 i = 0; i < (u32)VALUES; ++i) {
        screen::Text t;
        if (i == (u32)RATE) t.put(STEP_NAME[rate]);
        else t.put(value[i]).put("%");
        clawd::slot(canvas, i, NAMES[i], i == (u32)RATE ? rate * 512 : (int)udiv((u32)fx::held(value[i], 0, 100) << 10, 100u), t.s);
    }
}

extern "C" void spew_frame(const Op1fFrame* now) OP1F_NAMED("spew_frame");
extern "C" void spew_frame(const Op1fFrame* now) {
    if (now->bytes < (u32)fx::FRAME_LEVEL_4) return;
    if (!page.stood && op1f_page_stand_in(&op1f_card_spew, ASK, 0)) page.stood = 1;
    const u32 how = seen.how, where = seen.where;
    if (now->page == &op1f_card_spew && now->canvas != 0 && (how & (u32)OP1F_SHOWN_UP)) paint(now->canvas, now->ms | 1u, where, how);
}
