// tape echo for the OP-1 Field: an effect in the unit's own lists of effects (a sound's, shift and T3, and the
// master's on the mixer), through level 8 of open-field's base. A tape echo in time with the tempo. It changes no
// place of the firmware and names no address of it. MIT, this repository.
//
//   time      the blue knob: 1/32, 1/16t, 1/16, 1/8t, 1/16., 1/8, 1/4t, 1/8., 1/4, 1/4., 1/2 of the unit's tempo.
//             A new time is slid to, as a tape machine changes speed: the repeats bend in pitch on the way. 1/8.
//   feedback  the second knob: 0 to 98 hundredths. The loop soft-clips, so a lot of it thickens, not clips. 55
//   tone      the third knob: what each trip round the loop does to a repeat. 0 dark (the top goes, down to about
//             400 Hz), 50 open, 100 thin (the bottom goes, up to about 1.2 kHz). 35
//   mix       the red knob: 0 the sound as it came (bit for bit), 100 echo only. 35
// The tape's speed wanders a little by itself (wow and flutter), more audible on each repeat.
// Switched off (T3 on its page), the repeats ring out and nothing new goes in; once silent it does nothing.
//
// The sound is fxcore.h's echo: one 16-bit line in the middle, both sides hear it alike. Working memory: 256 KiB a
// place, 2.97 s. A time longer than that is halved until it fits.
// On the audio thread: no allocation, no file, no call, nothing divided, no 64-bit product.
#include "build_r6e_card.h"
#include "fx.h"

using namespace clawd;

enum { ASK = 0, VALUES = 4 };
enum { TIME = 0, FEEDBACK = 1, TONE = 2, MIX = 3 };
enum { STATE_BYTES = 262144, HEAD_BYTES = 256, LINE = (STATE_BYTES - HEAD_BYTES) / 2 };
static_assert(sizeof(fxc_echo) <= HEAD_BYTES, "the echo's head fits in front of its line");

extern "C" const Op1fCard op1f_card_tapeecho OP1F_NAMED("op1f_card_tapeecho");

static fx::Scratch scratch;
static fx::Seen seen;

extern "C" void tapeecho_process(const Op1fEffectBlock* now) OP1F_NAMED("tapeecho_process");
extern "C" void tapeecho_process(const Op1fEffectBlock* now) {
    if (now->bytes < (u32)fx::BLOCK_LEVEL_8 || now->state == 0) return;
    fxc_echo* echo = (fxc_echo*)now->state;
    if (now->fresh) fxc_echo_start(echo, (short*)now->state + HEAD_BYTES / 2, LINE);
    const u32 on = now->on;
    if (!on && fxc_echo_silent(echo)) return;
    const int* v = now->values;
    const u32 time = fxc_frames(fx::tick_q8(now->period), fxc_length_ticks[fx::held(v[TIME], 0, FXC_LENGTHS - 1)], LINE - FXC_ECHO_MARGIN);
    const int feedback = fx::q15(fx::held(v[FEEDBACK], 0, 98));
    int tone = fx::q15(fx::held(v[TONE], 0, 100));
    if (tone > 32767) tone = 32767;
    const u32 mix = fx::gain(fx::held(v[MIX], 0, 100)), keep = on ? (u32)fx::UNITY - mix : (u32)fx::UNITY;
    const u32 frames = now->frames > (u32)fx::FRAMES ? (u32)fx::FRAMES : now->frames;
    int* left = now->left;
    int* right = now->right;
    const u32 loud = fx::take(scratch, left, right, frames);
    fxc_echo_block(echo, scratch.left, scratch.right, frames, time, feedback, tone, (int)on);
    if (mix != 0)
        for (u32 i = 0; i < frames; ++i) {
            const int wet = fx::scaled(scratch.left[i] << 16, mix);
            left[i] = fx::add(fx::scaled(left[i], keep), wet);
            right[i] = fx::add(fx::scaled(right[i], keep), wet);
        }
    if (now->place == seen.where) {
        if (loud > seen.loud) seen.loud = loud;
        seen.period = now->period;
        seen.time = (u32)echo->time >> 8;
    }
}

// ---------------------------------------------------------------- the page, on the display thread

extern "C" void tapeecho_shown(unsigned where, unsigned how) OP1F_NAMED("tapeecho_shown");
extern "C" void tapeecho_shown(unsigned where, unsigned how) {
    seen.where = where;
    seen.how = how;
}

static const char* const NAMES[VALUES] = {"time", "feedback", "tone", "mix"};
static struct { fx::Ear ear; u32 stood; } page;

// A reel: a ring, as much tape wound on it as `wound` (0 to 256), three spokes at `turn`.
static void reel(void* canvas, int cx, int cy, int wound, int turn, unsigned tape) {
    screen::circle(canvas, cx, cy, 14 + ((wound * 12) >> 8), 3, tape);
    screen::circle(canvas, cx, cy, 28, 1, MID);
    for (int k = 0; k < 3; ++k) {
        const int a = turn + k * 21845;
        op1f_paint_line(canvas, cx + ((cosine(a) * 4) >> 14), cy + ((sine(a) * 4) >> 14), cx + ((cosine(a) * 11) >> 14), cy + ((sine(a) * 11) >> 14), 2, GREY);
    }
    op1f_paint_box(canvas, cx - 2, cy - 2, 4, 4, LIGHT);
}

// Clawd, in headphones, at a tape machine. The tape runs from the left reel down past the record head, along a loop
// that is as long as the time, past the play head and up to the right reel. Each sound that comes in is a mark on
// the tape at the record head; it rides the loop and reaches the play head when its repeat sounds, then goes round
// again, dimmer by the feedback. Tone colours the tape: ochre dark, light open, blue thin.
static void paint(void* canvas, u32 ms, u32 where, u32 how) {
    int value[VALUES];
    for (u32 i = 0; i < (u32)VALUES; ++i) {
        value[i] = 0;
        op1f_param_heard(&op1f_card_tapeecho, ASK, where, i, &value[i]);
    }
    const bool off = (how & (u32)OP1F_SHOWN_OFF) != 0;
    const int length = fx::held(value[TIME], 0, FXC_LENGTHS - 1), ticks = fxc_length_ticks[length];
    const int feedback = fx::q15(fx::held(value[FEEDBACK], 0, 98)), tone = fx::held(value[TONE], 0, 100);
    page.ear.listen(seen, ms);
    const u32 since = off ? 60000u : page.ear.since(ms);
    u32 every = fx::ticks_ms(seen.period ? seen.period : 60211200u, (u32)ticks);
    if (every < 1u) every = 1u;

    struct Floor { int operator()(int x, int y) const { return y > 150 ? 141 : ((x >> 3) + (y >> 3)) & 1 ? 60 : 0; } } floor;
    halftone(canvas, 140, 158, floor);

    const unsigned tape = tone < 40 ? OCHRE : tone > 60 ? LIGHT_BLUE : LIGHT_OCHRE;
    const int left_x = 232, right_x = 410, reel_y = 62, record_x = 262;
    const int loop = 40 + ((ticks * 100) >> 8), play_x = record_x + loop, deck = 122;      // the loop: 44 to 115 px
    const int turn = off ? 0 : spin(ms, 16777u + (u32)((192 - ticks) * 262));               // shorter times turn faster
    reel(canvas, left_x, reel_y, 256 - ((feedback * 200) >> 15), turn, tape);
    reel(canvas, right_x, reel_y, 56 + ((feedback * 200) >> 15), turn + 9000, tape);
    op1f_paint_line(canvas, left_x - 20, reel_y + 16, record_x, deck, 2, tape);
    op1f_paint_line(canvas, record_x, deck, play_x, deck, 2, tape);
    op1f_paint_line(canvas, play_x, deck, right_x + 20, reel_y + 16, 2, tape);
    op1f_paint_box(canvas, record_x - 5, deck + 3, 10, 9, RED);                            // the record head
    op1f_paint_box(canvas, play_x - 5, deck + 3, 10, 9, BLUE);                             // the play head
    op1f_paint_text(canvas, record_x - 8, deck + 15, "rec", DIM, 1);
    op1f_paint_text(canvas, play_x - 11, deck + 15, "play", DIM, 1);

    // the marks on the tape
    bool played = false;
    for (u32 n = 0; n < (u32)fx::Ear::STARTS && !off; ++n) {
        if (!page.ear.at[n]) continue;
        u32 age = ms - page.ear.at[n];
        int level = 32767;
        for (int trip = 0; trip < 6 && level > 2500; ++trip) {
            if (age < every) {
                const int x = record_x + (int)udiv(age * (u32)loop, every);
                const int tall = level > 16000 ? 8 : level > 8000 ? 6 : 4;
                op1f_paint_box(canvas, x - 2, deck - tall, 4, tall, level > 16000 ? WHITE : level > 6000 ? GREY : MID);
                if (trip > 0 && age < 110u) played = true;
                break;
            }
            age -= every;
            level = (level * feedback) >> 15;
        }
    }
    if (played) op1f_paint_box(canvas, play_x - 7, deck + 1, 14, 2, LIGHT_BLUE);

    Pose pose;
    pose.phones = 1;
    pose.eyes = off ? SHUT : since < 120u ? HAPPY : blink(ms) ? SHUT : OPEN;
    pose.right = 1;                                         // a hand on the machine
    if (!off) lean(pose, (sine(spin(ms, 9600u)) * 90) >> 14, 6);     // swaying with the tape's wander
    if (since < 120u) pose.lift -= 3;                       // a nod
    body(canvas, 60, 78, 6, pose);

    clawd::header(canvas, "tape echo", fxc_length_name[length], false, off);
    for (u32 i = 0; i < (u32)VALUES; ++i) {
        screen::Text t;
        if (i == (u32)TIME) t.put(fxc_length_name[length]);
        else if (i == (u32)TONE) t.put(tone < 40 ? "dark " : tone > 60 ? "thin " : "open ").put(tone);
        else t.put(value[i]).put("%");
        const int most = i == (u32)TIME ? FXC_LENGTHS - 1 : i == (u32)FEEDBACK ? 98 : 100;
        clawd::slot(canvas, i, NAMES[i], (int)udiv((u32)fx::held(value[i], 0, most) << 10, (u32)most), t.s);
    }
}

extern "C" void tapeecho_frame(const Op1fFrame* now) OP1F_NAMED("tapeecho_frame");
extern "C" void tapeecho_frame(const Op1fFrame* now) {
    if (now->bytes < (u32)fx::FRAME_LEVEL_4) return;
    if (!page.stood && op1f_page_stand_in(&op1f_card_tapeecho, ASK, 0)) page.stood = 1;
    const u32 how = seen.how, where = seen.where;
    if (now->page == &op1f_card_tapeecho && now->canvas != 0 && (how & (u32)OP1F_SHOWN_UP)) paint(now->canvas, now->ms | 1u, where, how);
}
