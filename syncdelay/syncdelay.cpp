// sync delay for the OP-1 Field: an effect in the unit's own lists of effects (a sound's, shift and T3, and the
// master's on the mixer), through level 8 of open-field's base. Clean repeats in time with the tempo that bounce
// left and right. It changes no place of the firmware and names no address of it. MIT, this repository.
//
//   time      the blue knob: 1/32, 1/16t, 1/16, 1/8t, 1/16., 1/8, 1/4t, 1/8., 1/4, 1/4., 1/2 of the unit's tempo
//             (t a triplet, . dotted). A new time fades in over 12 ms: no click, no pitch slide. 1/8. when picked
//   feedback  the second knob: how much of each repeat comes back as the next, 0 to 95 hundredths. 45
//   spread    the third knob: 0 repeats in the middle, 100 bounces all the way left and right. 100
//   mix       the red knob: 0 the sound as it came (bit for bit), 100 repeats only. 30
// Switched off (T3 on its page), the repeats ring out and nothing new goes in; once they are silent it does nothing.
//
// The sound is fxcore.h's delay (16-bit lines: the unit's 32-bit samples are taken down to 16 bits on the way in,
// and the dry sound is left at full depth). Working memory: 512 KiB a place, two lines of 2.97 s. A time longer
// than that (a half note under 41 bpm) is halved until it fits, so it stays in time.
// On the audio thread: no allocation, no file, no call, nothing divided, no 64-bit product.
#include "build_r6e_card.h"
#include "fx.h"

using namespace clawd;

enum { ASK = 0, VALUES = 4 };
enum { TIME = 0, FEEDBACK = 1, SPREAD = 2, MIX = 3 };
enum { STATE_BYTES = 524288, HEAD_BYTES = 256, LINE = (STATE_BYTES - HEAD_BYTES) / 4 };
static_assert(sizeof(fxc_delay) <= HEAD_BYTES, "the delay's head fits in front of its lines");

extern "C" const Op1fCard op1f_card_syncdelay OP1F_NAMED("op1f_card_syncdelay");

static fx::Scratch scratch;
static fx::Seen seen;

extern "C" void syncdelay_process(const Op1fEffectBlock* now) OP1F_NAMED("syncdelay_process");
extern "C" void syncdelay_process(const Op1fEffectBlock* now) {
    if (now->bytes < (u32)fx::BLOCK_LEVEL_8 || now->state == 0) return;
    fxc_delay* delay = (fxc_delay*)now->state;
    short* lines = (short*)now->state + HEAD_BYTES / 2;
    if (now->fresh) fxc_delay_start(delay, lines, lines + LINE, LINE);     // the lines forgotten, not cleared
    const u32 on = now->on;
    if (!on && fxc_delay_silent(delay)) return;           // switched off and rung out: the sound goes by
    const int* v = now->values;
    const u32 time = fxc_frames(fx::tick_q8(now->period), fxc_length_ticks[fx::held(v[TIME], 0, FXC_LENGTHS - 1)], LINE);
    const int feedback = fx::q15(fx::held(v[FEEDBACK], 0, 95)), spread = fx::q15(fx::held(v[SPREAD], 0, 100));
    const u32 mix = fx::gain(fx::held(v[MIX], 0, 100)), keep = on ? (u32)fx::UNITY - mix : (u32)fx::UNITY;
    const u32 frames = now->frames > (u32)fx::FRAMES ? (u32)fx::FRAMES : now->frames;
    int* left = now->left;
    int* right = now->right;
    const u32 loud = fx::take(scratch, left, right, frames);
    fxc_delay_block(delay, scratch.left, scratch.right, frames, time, feedback, spread, (int)on);
    if (mix != 0)                                         // at mix 0 the buffers are not written
        for (u32 i = 0; i < frames; ++i) {
            left[i] = fx::add(fx::scaled(left[i], keep), fx::scaled(scratch.left[i] << 16, mix));
            right[i] = fx::add(fx::scaled(right[i], keep), fx::scaled(scratch.right[i] << 16, mix));
        }
    if (now->place == seen.where) {
        if (loud > seen.loud) seen.loud = loud;
        seen.period = now->period;
    }
}

// ---------------------------------------------------------------- the page, on the display thread

extern "C" void syncdelay_shown(unsigned where, unsigned how) OP1F_NAMED("syncdelay_shown");
extern "C" void syncdelay_shown(unsigned where, unsigned how) {
    seen.where = where;
    seen.how = how;
}

static const char* const NAMES[VALUES] = {"time", "feedback", "spread", "mix"};
static struct { fx::Ear ear; u32 stood; } page;

// Clawd claps, and its echoes stand in a row to the right: one small Clawd a repeat, as far apart as the time is
// long, each dimmer by the feedback, the left repeats above and the right ones below as far as the spread. When a
// sound comes in Clawd claps, and each echo hops when its repeat sounds.
static void paint(void* canvas, u32 ms, u32 where, u32 how) {
    int value[VALUES];
    for (u32 i = 0; i < (u32)VALUES; ++i) {
        value[i] = 0;
        op1f_param_heard(&op1f_card_syncdelay, ASK, where, i, &value[i]);
    }
    const bool off = (how & (u32)OP1F_SHOWN_OFF) != 0;
    const int length = fx::held(value[TIME], 0, FXC_LENGTHS - 1), ticks = fxc_length_ticks[length];
    const int feedback = fx::q15(fx::held(value[FEEDBACK], 0, 95)), spread = fx::held(value[SPREAD], 0, 100);
    const int mix = fx::held(value[MIX], 0, 100);
    page.ear.listen(seen, ms);
    const u32 since = off ? 60000u : page.ear.since(ms);
    u32 every = fx::ticks_ms(seen.period ? seen.period : 60211200u, (u32)ticks);
    if (every < 1u) every = 1u;

    struct Floor { int operator()(int x, int y) const { return y > 150 ? 141 : ((x >> 3) + (y >> 3)) & 1 ? 60 : 0; } } floor;
    halftone(canvas, 140, 158, floor);

    const int apart = 48 + ((ticks * 88) >> 8), rise = (23 * fx::q15(spread)) >> 15;
    if (spread > 4) {
        op1f_paint_text(canvas, 466, 85 - rise + 8, "L", DIM, 1);
        op1f_paint_text(canvas, 466, 85 + rise + 8, "R", DIM, 1);
    }
    static const unsigned SHADE[5] = {LIGHT, GREY, MID, DIM, FAINT};
    int level = 9830 + ((22937 * fx::q15(mix)) >> 15);        // the first repeat as loud as the mix lets it, Q15
    for (int k = 0; k < 8; ++k) {
        const int x = 152 + k * apart;
        if (x + 42 > 462 || level < 1000) break;
        const int shade = level > 22000 ? 0 : level > 11000 ? 1 : level > 5500 ? 2 : level > 2700 ? 3 : 4;
        int up = 0;
        for (u32 n = 0; n < (u32)fx::Ear::STARTS && !off; ++n) {
            const u32 age = ms - page.ear.at[n], due = (u32)(k + 1) * every;
            if (page.ear.at[n] && age >= due && age < due + 140u) up = 5;
        }
        fx::small(canvas, x, 85 + (k & 1 ? rise : -rise), 3, SHADE[shade], up);
        level = (level * feedback) >> 15;
    }

    Pose pose;
    pose.eyes = off ? SHUT : since < 140u ? HAPPY : blink(ms) ? SHUT : OPEN;
    if (since < 140u) pose.left = pose.right = 2;         // a clap
    else idle(pose, since, 6);
    body(canvas, 40, 78, 6, pose);

    clawd::header(canvas, "sync delay", fxc_length_name[length], false, off);
    for (u32 i = 0; i < (u32)VALUES; ++i) {
        screen::Text t;
        if (i == (u32)TIME) t.put(fxc_length_name[length]);
        else t.put(value[i]).put("%");
        const int most = i == (u32)TIME ? FXC_LENGTHS - 1 : i == (u32)FEEDBACK ? 95 : 100;
        clawd::slot(canvas, i, NAMES[i], (int)udiv((u32)fx::held(value[i], 0, most) << 10, (u32)most), t.s);
    }
}

extern "C" void syncdelay_frame(const Op1fFrame* now) OP1F_NAMED("syncdelay_frame");
extern "C" void syncdelay_frame(const Op1fFrame* now) {
    if (now->bytes < (u32)fx::FRAME_LEVEL_4) return;
    if (!page.stood && op1f_page_stand_in(&op1f_card_syncdelay, ASK, 0)) page.stood = 1;
    const u32 how = seen.how, where = seen.where;
    if (now->page == &op1f_card_syncdelay && now->canvas != 0 && (how & (u32)OP1F_SHOWN_UP)) paint(now->canvas, now->ms | 1u, where, how);
}
