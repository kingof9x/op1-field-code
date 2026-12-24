/* fxcore.h: the sound of three tempo-synced effects, delay, echo and spew, shared by their OP-1 Field, original
 * OP-1 and OP-XY builds. Each device's own file converts its audio to and from this one's and mixes the result.
 * Copyright (C) 2026 Callum (kingof9x) and Claude.
 *
 * Plain C that is also C++. Whole numbers only: no floating point, no 64-bit products, and nothing divided but by
 * a power of two (which compiles to a shift), so it runs in an audio interrupt with no runtime library.
 *
 * Audio is Q15 held in an int: -32768 .. 32767 is full scale. A caller hands a block of dry samples and gets the
 * effect's wet signal back in the same arrays; it mixes wet and dry itself. Gains are Q15 too (32768 = 1).
 * The delay lines hold 16-bit samples in memory the caller owns. Nothing here reads a sample it has not written
 * since the line was started, so the memory need not be cleared first.
 * Every product is rounded toward zero and every feedback gain is below 1, so with no input each effect's tail
 * reaches exact silence; `quiet` then counts up to the line's length and fxc_*_silent() answers 1.
 *
 * Time: a caller passes `tick_q8`, the length of 1/96 of a beat in frames times 256, and a note length in such
 * ticks (a sixteenth note is 24). A length that does not fit the line is halved until it does, so it stays in time. */
#ifndef FXCORE_H
#define FXCORE_H

#ifdef __cplusplus
#define FXC_NULL 0
#else
#define FXC_NULL ((void *)0)
#endif

/* ---------------------------------------------------------------- small things */

/* a x g, g in Q15, rounded toward zero. |a| up to 65535 with g up to 32768 fits 32 bits. */
static inline int fxc_mul(int a, int g) { return (a * g) / 32768; }
static inline int fxc_sat(int x) { return x > 32767 ? 32767 : x < -32767 ? -32767 : x; }

/* A soft clip in the manner of tanh: x - 4/27 x^3, flat from 1.5 times full scale on. Small signals pass at unity
 * gain; the output never passes full scale, whatever goes in. */
static inline int fxc_soft(int x)
{
    unsigned a = (unsigned)(x < 0 ? -x : x), x2, x3;
    int y;
    if (a > 49151u) a = 49151u;
    x2 = (a * a) >> 16;                     /* a^2 / 2^16, at most 36863 */
    x3 = (x2 * a) >> 14;                    /* a^3 / 2^30: the cube in Q15, at most 110588 */
    y = (int)a - (int)((x3 * 4855u) >> 15); /* 4/27 in Q15 */
    return x < 0 ? -y : y;
}

/* The note lengths a time knob steps through on the OP-1 Field and the original OP-1 (the OP-XY uses its own
 * delay's eight): ticks of 1/96 of a beat, and the name a screen shows. `t` is a triplet, `.` dotted. */
enum { FXC_LENGTHS = 11, FXC_SIXTEENTH = 24 };
static const unsigned char fxc_length_ticks[FXC_LENGTHS] = { 12, 16, 24, 32, 36, 48, 64, 72, 96, 144, 192 };
static const char fxc_length_name[FXC_LENGTHS][6] = { "1/32", "1/16t", "1/16", "1/8t", "1/16.", "1/8", "1/4t", "1/8.",
                                                      "1/4", "1/4.", "1/2" };

/* `ticks` 96ths of a beat in frames, halved until it is no longer than `most`. */
static inline unsigned fxc_frames(unsigned tick_q8, unsigned ticks, unsigned most)
{
    unsigned d = (tick_q8 * ticks) >> 8;
    while (d > most) d >>= 1;
    return d < 1u ? 1u : d;
}

/* ---------------------------------------------------------------- a delay line of 16-bit samples */

typedef struct {
    short *at;              /* the caller's memory, `size` samples */
    unsigned size, head;    /* where the next sample is written */
    unsigned filled;        /* samples written since the line was started, at most `size` */
} fxc_line;

static inline void fxc_line_start(fxc_line *l, short *memory, unsigned size)
{
    l->at = memory; l->size = size; l->head = 0; l->filled = 0;
}
/* The sample written `age` writes ago (1 is the last), or silence if the line has not held that many yet. */
static inline int fxc_tap(const fxc_line *l, unsigned age)
{
    if (age > l->filled || age == 0u) return 0;
    return l->at[l->head >= age ? l->head - age : l->head + l->size - age];
}
static inline void fxc_push(fxc_line *l, int v)
{
    l->at[l->head] = (short)v;
    if (++l->head == l->size) l->head = 0;
    if (l->filled < l->size) ++l->filled;
}
/* Frames with nothing but silence written, counted a block at a time and held at the line's length. */
static inline unsigned fxc_quiet(unsigned quiet, unsigned frames, int wrote, unsigned size)
{
    if (wrote) return 0;
    quiet += frames;
    return quiet > size ? size : quiet;
}

/* ---------------------------------------------------------------- delay: clean repeats that bounce left and right
 *
 * The two sides' mean goes into the left line; each line feeds the other, so a sound comes back left, right, left,
 * each time softer by the feedback. With one line (right.at == 0) it repeats in the middle instead.
 * A new time is cross-faded in over 12 ms: no click and no pitch slide. */

enum { FXC_FADE = 512 };
typedef struct {
    fxc_line left, right;
    unsigned time, was;     /* the delay in frames, and the one being faded out */
    int fade;               /* frames of the cross-fade still to go */
    unsigned quiet;
} fxc_delay;

static inline void fxc_delay_start(fxc_delay *s, short *left, short *right, unsigned size)
{
    fxc_line_start(&s->left, left, size);
    fxc_line_start(&s->right, right, right ? size : 0u);
    s->time = s->was = 0; s->fade = 0; s->quiet = size;
}
static inline int fxc_delay_silent(const fxc_delay *s) { return s->quiet >= s->left.size; }

/* One block. left / right: dry in, wet out (right may be FXC_NULL with one line). time: frames, 1 .. size.
 * feedback: 0 .. 31130 (0.95). spread: 0 both sides alike .. 32768 all the way left and right.
 * on: 0 lets the repeats ring out with nothing new going in. */
static inline void fxc_delay_block(fxc_delay *s, int *left, int *right, unsigned frames, unsigned time, int feedback,
                                   int spread, int on)
{
    const int far = (32768 - spread) >> 1;      /* what each side gives the other */
    int wrote = 0;
    unsigned i;
    if (time > s->left.size) time = s->left.size;
    if (s->time == 0u) s->time = s->was = time;
    for (i = 0; i < frames; ++i) {
        int a, b = 0, in;
        if (s->fade == 0 && time != s->time) { s->was = s->time; s->time = time; s->fade = FXC_FADE; }
        a = fxc_tap(&s->left, s->time);
        if (s->right.at) b = fxc_tap(&s->right, s->time);
        if (s->fade) {
            const int a0 = fxc_tap(&s->left, s->was), b0 = s->right.at ? fxc_tap(&s->right, s->was) : 0;
            const int k = FXC_FADE - s->fade;   /* how far in the new time is, 0 .. 511 */
            a = a0 + ((a - a0) * k) / FXC_FADE;
            b = b0 + ((b - b0) * k) / FXC_FADE;
            --s->fade;
        }
        if (s->right.at) {
            const int to_left = fxc_sat((on ? (left[i] + right[i]) / 2 : 0) + fxc_mul(b, feedback));
            const int to_right = fxc_mul(a, feedback);
            const int apart = fxc_mul(a - b, far);
            fxc_push(&s->left, to_left);
            fxc_push(&s->right, to_right);
            wrote |= to_left | to_right;
            left[i] = a - apart;
            right[i] = b + apart;
        } else {
            in = fxc_sat((on ? left[i] : 0) + fxc_mul(a, feedback));
            fxc_push(&s->left, in);
            wrote |= in;
            left[i] = a;
            if (right) right[i] = a;
        }
    }
    s->quiet = fxc_quiet(s->quiet, frames, wrote, s->left.size);
}

/* ---------------------------------------------------------------- echo: a tape echo
 *
 * One line in the middle. What sets it apart from the delay: a new time is not faded in but slid to, so the
 * repeats bend in pitch as a tape machine's do; the tape's speed wanders a little (wow and flutter), more audible
 * each time round; every repeat passes a tone filter, so repeats get darker (or thinner) as they go; and the loop
 * soft-clips, so high feedback thickens and compresses instead of clipping hard. */

typedef struct {
    fxc_line line;
    int time;               /* the delay now, frames x 256: it glides to the time asked */
    unsigned wow, flutter;  /* phases, 2^32 a turn */
    int low, high;          /* the tone filter's two states */
    unsigned quiet;
} fxc_echo;

static inline void fxc_echo_start(fxc_echo *s, short *memory, unsigned size)
{
    fxc_line_start(&s->line, memory, size);
    s->time = 0; s->wow = s->flutter = 0; s->low = s->high = 0; s->quiet = size;
}
static inline int fxc_echo_silent(const fxc_echo *s) { return s->quiet >= s->line.size && s->low == 0 && s->high == 0; }
enum { FXC_ECHO_SHORTEST = 64, FXC_ECHO_MARGIN = 48 };  /* frames: the shortest delay, and room for the wander */

/* A one-pole filter's step toward x, never stalling short of it: so with silence in, its state reaches 0. */
static inline int fxc_toward(int state, int x, int k)
{
    const int diff = x - state;
    int step = fxc_mul(diff, k);
    if (step == 0) step = (diff > 0) - (diff < 0);
    return state + step;
}
/* A sine-like wave from a phase: a parabola each half turn, -32768 .. 32768. */
static inline int fxc_wave(unsigned phase)
{
    const int x = (int)(phase >> 16) - 32768;
    return (x * (32768 - (x < 0 ? -x : x))) / 8192;
}

/* One block. left / right: dry in, wet out, the same on both sides (right may be FXC_NULL).
 * time: frames. feedback: 0 .. 32112 (0.98). tone: 0 dark .. 16384 open .. 32767 thin. on: as the delay's. */
static inline void fxc_echo_block(fxc_echo *s, int *left, int *right, unsigned frames, unsigned time, int feedback,
                                  int tone, int on)
{
    const unsigned most = s->line.size - (unsigned)FXC_ECHO_MARGIN;
    int target, low_k, high_k, wrote = 0;
    unsigned i;
    if (time > most) time = most;
    if (time < (unsigned)FXC_ECHO_SHORTEST) time = FXC_ECHO_SHORTEST;
    target = (int)(time << 8);
    if (s->time == 0) s->time = target;
    if (tone < 16384) {                         /* dark: the low-pass comes down from 12 kHz to about 400 Hz */
        const int u = tone * 2;
        low_k = 1800 + fxc_mul(fxc_mul(u, u), 27000 - 1800);
        high_k = 280;                           /* and the rumble below 60 Hz always goes */
    } else {                                    /* thin: the high-pass comes up to about 1.2 kHz */
        const int u = (tone - 16384) * 2;
        low_k = 27000;
        high_k = 280 + fxc_mul(fxc_mul(u, u), 4900);
    }
    for (i = 0; i < frames; ++i) {
        const int diff = target - s->time;
        int step = diff / 2048, age, near, away, x, y, in, to;
        if (step == 0) step = (diff > 0) - (diff < 0);
        s->time += step;
        s->wow += 54540u;                       /* 0.56 Hz */
        s->flutter += 603800u;                  /* 6.2 Hz */
        /* the wander: 40 frames of wow and 1.5 of flutter, about 0.3 % and 0.13 % of pitch at most */
        age = s->time + (fxc_wave(s->wow) * 10240) / 32768 + (fxc_wave(s->flutter) * 384) / 32768;
        if (age < 2 * 256) age = 2 * 256;
        near = fxc_tap(&s->line, (unsigned)age >> 8);
        away = fxc_tap(&s->line, ((unsigned)age >> 8) + 1u);
        x = near + ((away - near) * (age & 255)) / 256;
        s->low = fxc_toward(s->low, x, low_k);
        s->high = fxc_toward(s->high, s->low, high_k);
        y = s->low - s->high;
        in = on ? (right ? (left[i] + right[i]) / 2 : left[i]) : 0;
        to = fxc_soft(in + fxc_mul(y, feedback));
        fxc_push(&s->line, to);
        wrote |= to;
        y = fxc_sat(y);
        left[i] = y;
        if (right) right[i] = y;
    }
    s->quiet = fxc_quiet(s->quiet, frames, wrote, s->line.size);
}

/* ---------------------------------------------------------------- spew: a glitch delay that jumps on the beat
 *
 * A short feedback delay, the two sides feeding each other (with one line, itself), with a soft clip inside the
 * loop. On every step of a tempo clock its time jumps, with no fade and no slide, to one drawn at random: a few
 * milliseconds (a metallic ring whose pitch `chaos` moves) or a 32nd or 16th note (a stutter in time). `chaos`
 * also sets how often the ring is drawn against the stutter. While `on` the input goes in through an 18 ms
 * attack; released, it closes over 65 ms, the feedback drops to 0.42 and what is in the lines rings out. */

typedef struct {
    fxc_line left, right;
    unsigned time;          /* the delay in frames, 0 before the first step */
    int level;              /* the input's envelope, 0 .. 32767 */
    int count;              /* frames x 256 to the next step, when the effect counts steps itself */
    unsigned seed, steps;   /* the random number, and how many steps so far (a screen watches it) */
    int was_on;
    unsigned quiet;
} fxc_spew;

enum { FXC_SPEW_SHORTEST = 180, FXC_SPEW_LONGEST = 16317 };     /* frames: 4 ms and 370 ms */
enum { FXC_STEP_FREE = -1, FXC_STEP_NONE = 0, FXC_STEP_NOW = 1 };

static inline void fxc_spew_start(fxc_spew *s, short *left, short *right, unsigned size)
{
    fxc_line_start(&s->left, left, size);
    fxc_line_start(&s->right, right, right ? size : 0u);
    s->time = 0; s->level = 0; s->count = 0; s->seed = 0x2545f491u; s->steps = 0; s->was_on = 0; s->quiet = size;
}
static inline int fxc_spew_silent(const fxc_spew *s) { return s->level == 0 && s->quiet >= s->left.size; }

/* A step: the next delay time. chaos 0 .. 32767. */
static inline void fxc_spew_step(fxc_spew *s, unsigned tick_q8, int chaos)
{
    static const unsigned short ring[3] = { 265, 485, 662 };     /* 6, 11 and 15 ms at 44.1 kHz */
    unsigned r, most = s->left.size < (unsigned)FXC_SPEW_LONGEST ? s->left.size : (unsigned)FXC_SPEW_LONGEST, d;
    s->seed = s->seed * 1664525u + 1013904223u;
    r = s->seed >> 8;
    if ((int)(r & 32767u) < 6554 + fxc_mul(chaos, 19661)) {      /* a ring: 20 % of steps .. 80 % */
        const unsigned scale = (unsigned)(18022 + fxc_mul(chaos, 29491));   /* 0.55 .. 1.45 */
        d = (ring[(((r >> 15) & 255u) * 3u) >> 8] * scale) >> 15;
    } else {
        d = fxc_frames(tick_q8, (r >> 15) & 1u ? FXC_SIXTEENTH : FXC_SIXTEENTH / 2, most);
    }
    if (d < (unsigned)FXC_SPEW_SHORTEST) d = FXC_SPEW_SHORTEST;
    if (d > most) d = most;
    s->time = d;
    ++s->steps;
}

/* One block. left / right: dry in, wet out (right may be FXC_NULL with one line). level_out, if given, gets the
 * input envelope frame by frame (0 .. 32767) for the caller to duck the dry sound with.
 * chaos, feedback: 0 .. 32767. step_ticks: the clock's step in 96ths of a beat (24 = a sixteenth).
 * step: FXC_STEP_FREE counts steps itself from tick_q8; a caller that knows where the beat is passes FXC_STEP_NOW
 * on a block a step falls in and FXC_STEP_NONE on the others. */
static inline void fxc_spew_block(fxc_spew *s, int *left, int *right, short *level_out, unsigned frames,
                                  unsigned tick_q8, unsigned step_ticks, int chaos, int feedback, int on, int step)
{
    const int back = on ? 14746 + fxc_mul(feedback, 14090) : 13763;     /* 0.45 .. 0.88 held, 0.42 released */
    const int every = (int)(tick_q8 * step_ticks);
    int wrote = 0;
    unsigned i;
    if (on && !s->was_on) { step = FXC_STEP_NOW; s->count = every; }    /* a press steps at once */
    else if (step == FXC_STEP_FREE) {
        s->count -= (int)(frames << 8);
        if (s->count <= 0) { s->count += every; if (s->count <= 0) s->count = every; step = FXC_STEP_NOW; }
    }
    s->was_on = on;
    if (step == FXC_STEP_NOW || s->time == 0u) fxc_spew_step(s, tick_q8, chaos);
    for (i = 0; i < frames; ++i) {
        int a, b, to_left, to_right, wet;
        s->level += on ? 41 : -11;
        if (s->level > 32767) s->level = 32767;
        if (s->level < 0) s->level = 0;
        wet = 18022 + fxc_mul(s->level, 9830);                           /* 0.55 released .. 0.85 held */
        a = fxc_tap(&s->left, s->time);
        if (s->right.at) {
            b = fxc_tap(&s->right, s->time);
            to_left = fxc_soft(fxc_mul(fxc_mul(left[i], 26870), s->level) + fxc_mul(b, back));
            to_right = fxc_soft(fxc_mul(fxc_mul(right[i], 26870), s->level) + fxc_mul(a, back));
            fxc_push(&s->left, to_left);
            fxc_push(&s->right, to_right);
            wrote |= to_left | to_right;
            left[i] = fxc_mul(a, wet);
            right[i] = fxc_mul(b, wet);
        } else {
            to_left = fxc_soft(fxc_mul(fxc_mul(left[i], 26870), s->level) + fxc_mul(a, back));
            fxc_push(&s->left, to_left);
            wrote |= to_left;
            left[i] = fxc_mul(a, wet);
            if (right) right[i] = left[i];
        }
        if (level_out) level_out[i] = (short)s->level;
    }
    s->quiet = fxc_quiet(s->quiet, frames, wrote, s->left.size);
}
#endif
