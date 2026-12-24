// SPDX-License-Identifier: AGPL-3.0-only
//
// Timestretch for the OP-1 Field: a synth engine for open-field (level 9, OS 1.7.3, base 39 or later for the
// sample drop), in the unit's engine list (shift and T1 on a synth sound).
//
// It plays a clip lifted from the tape, as the unit's own sampler does: lift a piece of tape in tape mode, come back
// to this engine's page and press drop. Keys play the clip from its start marker; middle C plays it at its own
// pitch.
//
// Two modes (shift + grey):
//   repitch      the clip plays faster or slower and its pitch moves with it, like a tape (the key, the pitch knob
//                and the tempo all set the speed)
//   timestretch  the speed of the clip follows the project tempo, and the key and pitch knob set its pitch on their
//                own: two playheads, one keeping time and one reading at the pitch, joined by a short crossfade
//                whenever they drift more than 40 ms apart
// The tempo knob is the clip's own tempo: when the project runs at another tempo the clip is played to fit it.
//
// The splice (timestretch mode) is Timestretch's (etcetc000/open-xy-core-machines at 2751a69,
// machines/timestretch/stretch.h, AGPL-3.0), itself adapted from heavylight-industries/capicola (AGPL-3.0): the same
// drift budget (kLeashFrames, 1764 frames at 44.1 kHz), the same smoothstep crossfade (smooth, mix) and the same
// placement of the incoming grain half a fade on the far side of the time clock. Timestretch's keyframe analysis
// (analysis.h) is not carried over: a splice here starts as soon as the drift passes the budget.
//
// Values: knobs start, end, pitch, tempo; with shift play (loop or once), reverse, mode, volume.
#include "build_r6e_card.h"
#include "port.h"
#include "clawd.h"

typedef unsigned u32;
typedef int i32;

extern "C" const Op1fCard op1f_card_timestretch OP1F_NAMED("op1f_card_timestretch");
extern "C" int op1f_extra_engine_twice(const Op1fCard* card, const char* name) OP1F_NAMED("op1f_extra_engine_twice") __attribute__((weak));

enum { VALUES = 8, FRAMES = 128, ASK = 0, FRAME_LEVEL_4 = 40, BLOCK_LEVEL_9 = 52, PLACES = 8, DROP_KEY = 11 };
enum { START, END, PITCH, TEMPO, PLAY, REVERSE, MODE, VOLUME };
enum { PITCH_LOW = -24, TEMPO_LOW = 40, TEMPO_HIGH = 240 };

namespace ts {
// From Timestretch's stretch.h (AGPL-3.0): the drift budget and the crossfade's shape.
const u32 kOne = 16384;
const u32 kLeashFrames = 1764;                          // 40 ms at 44.1 kHz
inline u32 smooth(u32 p) {
    const u32 square = (p * p) >> 14;
    return (square * (3 * kOne - 2 * p)) >> 14;
}
inline i32 mix(i32 a, i32 b, u32 p) { return a + ((b - a) * (i32)p >> 14); }
// From Timestretch's pitch.h: Q12 ratios of the semitones -24 to +24.
const u32 SEMITONES[49] = {
    1024, 1085, 1149, 1218, 1290, 1367, 1448, 1534, 1625, 1722, 1825, 1933,
    2048, 2170, 2299, 2435, 2580, 2734, 2896, 3069, 3251, 3444, 3649, 3866,
    4096, 4340, 4598, 4871, 5161, 5468, 5793, 6137, 6502, 6889, 7298, 7732,
    8192, 8679, 9195, 9742, 10321, 10935, 11585, 12274, 13004, 13777, 14596, 15464, 16384};
// A Q12 multiply without a wide product (pitch.h's scale_pitch).
inline u32 scale(u32 value, u32 ratio) { return (value >> 12) * ratio + (((value & 4095u) * ratio) >> 12); }
// The high word of a 32 x 32 product, in 16-bit halves (a pack links no 64-bit runtime).
inline u32 mulhi(u32 a, u32 b) {
    const u32 al = a & 0xffffu, ah = a >> 16, bl = b & 0xffffu, bh = b >> 16;
    const u32 ll = al * bl, lh = al * bh, hl = ah * bl, hh = ah * bh;
    const u32 mid = (ll >> 16) + (lh & 0xffffu) + (hl & 0xffffu);
    return hh + (lh >> 16) + (hl >> 16) + (mid >> 16);
}
// A key's step (2^32 x f / 88200) as source frames per output frame, Q16: middle C (261.63 Hz) reads the 44.1 kHz
// clip at its own speed, half a frame for each of the OP-1's 88.2 kHz frames. 11046847 = 32768 x 88200 / 261.6256.
inline u32 speed_of_step(u32 step) { return mulhi(step, 11046847u); }
}

// A playhead: whole frames into the region (in playing order), a Q16 fraction, and the times it went round.
struct Head { u32 frame, fraction, lap; };

struct VoiceMemory {
    Head ideal, actual, incoming;   // ideal keeps time; actual reads at the pitch; incoming fades in during a splice
    u32 splicing, fade;             // fade: Q30, 0 to 0x40000000
    u32 begun, finished, clip;      // clip: the clip generation the heads belong to
    u32 region_low, region_frames;
    i32 level;                      // Q15, follows 32767 while playing and 0 when quiet or finished
};

// The clips, one a synth slot: the display thread writes, render reads. A new clip is put in with its frames 0
// first and its frames last, so render never pairs new frames with an old address.
struct Clip {
    const short* volatile data;
    volatile u32 frames, stereo, generation;
};
static Clip clips[PLACES];
static volatile u32 quiet[PLACES];                 // a drop under way into that slot: voices fade out
static volatile u32 playhead[PLACES], heard[PLACES];   // for the page: where a voice last read, and a count of blocks

static void set_clip(u32 place, const short* data, u32 frames, u32 stereo) {
    Clip& c = clips[place];
    if (c.data == data && c.frames == frames && c.stereo == stereo) return;
    c.frames = 0;
    c.data = data;
    c.stereo = stereo ? 1u : 0u;
    c.generation = c.generation + 1u;
    c.frames = data ? frames : 0u;
}

static inline void advance(Head& h, u32 speed, u32 frames) {
    h.fraction += speed;
    h.frame += h.fraction >> 16;
    h.fraction &= 0xffffu;
    while (h.frame >= frames) {
        h.frame -= frames;
        ++h.lap;
    }
}

struct Source {
    const short* data;
    u32 low, frames, stereo, reverse;
};

// The clip's sound at a playhead, 16-bit, linear between frames (a stereo clip is read as mono).
static inline i32 read(const Source& s, const Head& h) {
    const u32 next = h.frame + 1u < s.frames ? h.frame + 1u : 0u;
    const u32 a_at = s.reverse ? s.low + s.frames - 1u - h.frame : s.low + h.frame;
    const u32 b_at = s.reverse ? s.low + s.frames - 1u - next : s.low + next;
    i32 a, b;
    if (s.stereo) {
        a = ((i32)s.data[a_at * 2u] + (i32)s.data[a_at * 2u + 1u]) >> 1;
        b = ((i32)s.data[b_at * 2u] + (i32)s.data[b_at * 2u + 1u]) >> 1;
    } else {
        a = s.data[a_at];
        b = s.data[b_at];
    }
    return a + (((b - a) * (i32)(h.fraction >> 1)) >> 15);
}

// How far the reading head is from the time clock, in frames, laps unwrapped.
static inline i32 drift(const Head& actual, const Head& ideal, u32 frames) {
    i32 laps = (i32)(actual.lap - ideal.lap);
    if (laps > 2) laps = 2;
    if (laps < -2) laps = -2;
    return laps * (i32)frames + (i32)actual.frame - (i32)ideal.frame;
}

// A splice begins: the incoming grain at the time clock, seated half a fade on the far side of it (stretch.h's
// splice_begin), so the reading head's drift swings around the beat instead of always one way.
static void splice_begin(VoiceMemory& m, u32 time_speed, u32 pitch_speed, u32 frames) {
    m.incoming = m.ideal;
    u32 offset = ts::kLeashFrames / 2u;
    if (offset > frames >> 2) offset = frames >> 2;
    Head& h = m.incoming;
    if (pitch_speed > time_speed) {
        if (!h.lap && offset > h.frame) offset = h.frame;
        if (offset > h.frame) {
            h.frame = frames - (offset - h.frame);
            --h.lap;
        } else h.frame -= offset;
    } else if (pitch_speed < time_speed) {
        h.frame += offset;
        while (h.frame >= frames) {
            h.frame -= frames;
            ++h.lap;
        }
    }
    m.fade = 0;
    m.splicing = 1;
}

// The clip's tempo against the project's, Q12: how many clip beats go by in one project beat.
static u32 tempo_ratio(u32 period, int bpm) {
    if (period == 0) return 4096u;
    if (bpm < TEMPO_LOW) bpm = TEMPO_LOW;
    if (bpm > TEMPO_HIGH) bpm = TEMPO_HIGH;
    const u32 project_beat = (period * 3u) >> 13;           // frames at 44.1 kHz (level 6)
    if (project_beat == 0) return 4096u;
    const u32 clip_beat = port::udiv(2646000u, (u32)bpm);   // 60 s x 44100 / bpm
    u32 ratio = port::udiv(clip_beat << 12, project_beat);
    if (ratio < 1024u) ratio = 1024u;                       // a quarter to four times the speed
    if (ratio > 16384u) ratio = 16384u;
    return ratio;
}

static void silence(int* out) {
    for (u32 k = 0; k < (u32)FRAMES; ++k) out[k] = 0;
}

extern "C" void timestretch_render(const Op1fVoiceBlock* now) OP1F_NAMED("timestretch_render");
extern "C" void timestretch_render(const Op1fVoiceBlock* now) {
    int* out = now->out;
    VoiceMemory* m = (VoiceMemory*)now->state;
    if (now->bytes < (u32)BLOCK_LEVEL_9 || m == 0) {
        silence(out);
        return;
    }
    const u32 place = now->slot & 7u;
    if (now->events & (u32)OP1F_VOICE_FRESH) {
        u32* words = (u32*)m;
        for (u32 i = 0; i < (u32)(sizeof(VoiceMemory) / 4u); ++i) words[i] = 0;
    }
    const int* v = now->values;
    // The clip, as render may take it: frames first, then the rest.
    const Clip& c = clips[place];
    const u32 frames = c.frames;
    const short* data = c.data;
    const u32 stereo = c.stereo, generation = c.generation;
    if (now->events & (u32)OP1F_VOICE_BEGINS) {
        m->ideal = m->actual = m->incoming = Head();
        m->splicing = 0;
        m->fade = 0;
        m->begun = 1;
        m->finished = 0;
        m->clip = generation;
    }
    if (!m->begun || frames < 64u || data == 0) {
        m->level = 0;
        silence(out);
        return;
    }
    // The region between the markers; at least 64 frames.
    u32 low = ((frames >> 5) * (u32)(v[START] < 0 ? 0 : v[START])) >> 10;
    u32 high = v[END] >= 32767 ? frames : ((frames >> 5) * (u32)(v[END] < 0 ? 0 : v[END])) >> 10;
    if (low > high) { const u32 t = low; low = high; high = t; }
    if (high > frames) high = frames;
    if (high - low < 64u) {
        if (low + 64u <= frames) high = low + 64u;
        else low = frames - 64u, high = frames;
    }
    const u32 region = high - low;
    if (m->clip != generation) {                       // a new clip: start again from the marker
        m->ideal = m->actual = m->incoming = Head();
        m->splicing = 0;
        m->clip = generation;
    }
    if (m->ideal.frame >= region) m->ideal.frame = 0;
    if (m->actual.frame >= region) m->actual.frame = 0;
    if (m->incoming.frame >= region) m->incoming.frame = 0;
    m->region_low = low;
    m->region_frames = region;

    const Source s = {data, low, region, stereo, v[REVERSE] > 0 ? 1u : 0u};
    const u32 once = v[PLAY] > 0, stretching = v[MODE] > 0;
    int semitone = v[PITCH] - PITCH_LOW;
    if (semitone < 0) semitone = 0;
    if (semitone > 48) semitone = 48;
    const u32 tempo = tempo_ratio(now->period, v[TEMPO]);
    const u32 note = ts::scale(ts::speed_of_step(now->step), ts::SEMITONES[semitone]);
    u32 pitch_speed = stretching ? note : ts::scale(note, tempo);
    u32 time_speed = ts::scale(32768u, tempo);
    if (pitch_speed > (32u << 16)) pitch_speed = 32u << 16;     // at most 32 frames a frame
    if (pitch_speed == 0) pitch_speed = 1;
    const i32 volume = v[VOLUME] < 0 ? 0 : v[VOLUME] > 32767 ? 32767 : v[VOLUME];
    const i32 target = quiet[place] ? 0 : 32767;
    const u32 fade_step = 0x40000000u / 3528u;                   // 40 ms at 88.2 kHz (a constant: no division)

    i32 level = m->level;
    for (u32 k = 0; k < (u32)FRAMES; ++k) {
        // The level glides to its target over about 0.7 ms: no click when a drop quiets the voice or a clip ends.
        const i32 goal = m->finished ? 0 : target;
        if (level < goal) level = level + 512 > goal ? goal : level + 512;
        else if (level > goal) level = level - 512 < goal ? goal : level - 512;
        i32 x;
        if (m->finished && level == 0) x = 0;
        else if (!stretching) {
            x = read(s, m->actual);
            if (!m->finished) {
                advance(m->actual, pitch_speed, region);
                if (once && m->actual.lap) { m->finished = 1; m->actual.frame = region - 1u; m->actual.fraction = 0; m->actual.lap = 0; }
            }
        } else {
            if (!m->splicing) {
                const i32 d = drift(m->actual, m->ideal, region);
                if (d > (i32)ts::kLeashFrames || d < -(i32)ts::kLeashFrames) splice_begin(*m, time_speed, pitch_speed, region);
            }
            x = read(s, m->actual);
            if (m->splicing) {
                const i32 y = read(s, m->incoming);
                x = ts::mix(x, y, ts::smooth(m->fade >> 16));
            }
            if (!m->finished) {
                advance(m->ideal, time_speed, region);
                advance(m->actual, pitch_speed, region);
                if (m->splicing) {
                    advance(m->incoming, pitch_speed, region);
                    m->fade += fade_step;
                    if (m->fade >= 0x40000000u) {
                        m->actual = m->incoming;
                        m->splicing = 0;
                    }
                }
                if (once && m->ideal.lap) m->finished = 1;
            }
        }
        out[k] = ((x * level) >> 15) * volume * 2;     // 16-bit x Q15 x Q15, to Q31
    }
    m->level = level;
    playhead[place] = low + (s.reverse ? region - 1u - m->actual.frame : m->actual.frame);
    heard[place] = heard[place] + 1u;
}

extern "C" void timestretch_reset(unsigned slot, unsigned voice, void* state) OP1F_NAMED("timestretch_reset");
extern "C" void timestretch_reset(unsigned slot, unsigned voice, void* state) {
    (void)slot;
    (void)voice;
    if (state == 0) return;
    u32* words = (u32*)state;
    for (u32 i = 0; i < (u32)(sizeof(VoiceMemory) / 4u); ++i) words[i] = 0;
}

// ---------------------------------------------------------------- the drop

static volatile u32 shown_where = 8, shown_how;
static volatile u32 drop_place, drop_ticket, drop_down;

extern "C" void timestretch_shown(unsigned where, unsigned how) OP1F_NAMED("timestretch_shown");
extern "C" void timestretch_shown(unsigned where, unsigned how) {
    shown_where = where;
    shown_how = how;
}

// The drop key on this engine's page: on its down the slot's voices fade out (the unit mutes nothing while it writes
// the sample); on its up the drop is asked for. docs/sample.md of open-field.
extern "C" int timestretch_input(const Op1fInput* e) OP1F_NAMED("timestretch_input");
extern "C" int timestretch_input(const Op1fInput* e) {
    if (e->key != (u32)DROP_KEY || e->what == (u32)OP1F_TURN) return 0;
    if (e->what == (u32)OP1F_DOWN) {
        const u32 where = shown_where;
        if (!e->mine || where >= (u32)PLACES || !(shown_how & (u32)OP1F_SHOWN_UP) || drop_ticket) return 0;
        drop_place = where;
        drop_down = 1;
        quiet[where] = 1;
        return 1;
    }
    if (e->what != (u32)OP1F_UP || !drop_down) return 0;     // an up comes only for a down this pack took
    drop_down = 0;
    const int ticket = op1f_sample_drop(&op1f_card_timestretch, ASK, drop_place);
    if (ticket > 0) drop_ticket = (u32)ticket;
    else quiet[drop_place] = 0;
    return 1;
}

// ---------------------------------------------------------------- the page

static struct {
    u32 stood, refusal_said, twice, mark_said;
    u32 drop_said;
    // The clip's outline for the slot on the page: for each of 432 columns, the lowest and the highest of every frame
    // in its span, in pixels above the middle. Read some thousand frames a picture until the clip is through.
    const short* data;
    u32 frames, stereo, place, built;
    u32 at, column_end, rest;           // the next frame to read, where its column ends, and the remainder carried
    u32 each, over;                     // frames a column, and the remainder
    i32 low, high;                      // of the column under way
    signed char lowest[432], highest[432];
    u32 heard, heard_ms;
} page;

static const char* const NAMES[VALUES] = {"start", "end", "pitch", "tempo", "play", "reverse", "mode", "volume"};

// Hundredths of a second of frames at 44.1 kHz.
static int hundredths(u32 frames) { return (int)port::udiv(frames + 220u, 441u); }

static void value_text(u32 i, int v, u32 frames, screen::Text& t, int& fraction) {
    switch (i) {
        case START: case END: {
            fraction = v >> 5;
            const u32 at = (i == END && v >= 32767) ? frames : ((frames >> 5) * (u32)(v < 0 ? 0 : v)) >> 10;
            t.fixed(hundredths(at), 2).put(" s");
            break;
        }
        case PITCH:
            fraction = ((v - PITCH_LOW) * 1365) >> 6;              // x 1024 / 48
            if (v > 0) t.put("+");
            t.put(v).put(" st");
            break;
        case TEMPO:
            fraction = ((v - TEMPO_LOW) * 5243) >> 10;             // x 1024 / 200
            t.put(v).put(" bpm");
            break;
        case PLAY: fraction = v > 0 ? 1024 : 0; t.put(v > 0 ? "once" : "loop"); break;
        case REVERSE: fraction = v > 0 ? 1024 : 0; t.put(v > 0 ? "on" : "off"); break;
        case MODE: fraction = v > 0 ? 1024 : 0; t.put(v > 0 ? "stretch" : "repitch"); break;
        default: fraction = v >> 5; t.put((v * 100 + 16384) >> 15).put("%"); break;
    }
}

// The outline is the sample itself: 432 columns from x 24, a full-scale peak 40 pixels from the middle line, row 66.
enum { LEFT = 24, COLUMNS = 432, MIDDLE = 66, TALL = 40, READ_A_PICTURE = 24576 };

static void outline_begin(const Clip& c, u32 place, u32 frames) {
    page.place = place;
    page.data = c.data;
    page.frames = frames;
    page.stereo = c.stereo;
    page.built = 0;
    page.each = port::udiv(frames, (u32)COLUMNS);
    page.over = frames - page.each * (u32)COLUMNS;
    page.at = 0;
    page.rest = page.over;
    page.column_end = page.each;
    page.low = 32767;
    page.high = -32768;
}

// Column n spans the frames from n x frames / 432 to (n + 1) x frames / 432, to the frame; no frame is left out.
static void outline_read(u32 budget) {
    if (!page.data) return;
    while (page.built < (u32)COLUMNS && budget) {
        u32 end = page.column_end;
        if (end <= page.at) end = page.at + 1u;                  // a clip of fewer frames than columns
        if (end - page.at > budget) end = page.at + budget;
        budget -= end - page.at;
        i32 low = page.low, high = page.high;
        const short* from = page.data;
        for (u32 f = page.at; f < end; ++f) {
            const i32 x = page.stereo ? ((i32)from[f * 2u] + (i32)from[f * 2u + 1u]) >> 1 : (i32)from[f];
            if (x < low) low = x;
            if (x > high) high = x;
        }
        page.low = low;
        page.high = high;
        page.at = end;
        if (end < page.column_end) return;                       // the rest of this column with the next picture
        page.lowest[page.built] = (signed char)((low * TALL + 16384) >> 15);
        page.highest[page.built] = (signed char)((high * TALL + 16384) >> 15);
        ++page.built;
        page.at = page.column_end;
        page.column_end += page.each;
        page.rest += page.over;
        if (page.rest >= (u32)COLUMNS) { page.rest -= (u32)COLUMNS; ++page.column_end; }
        page.low = 32767;
        page.high = -32768;
    }
}

// The column a frame is drawn in.
static int column_of(u32 frame, u32 frames) {
    while (frames > 9900000u) { frame >>= 1; frames >>= 1; }
    const u32 c = port::udiv(frame * (u32)COLUMNS, frames);
    return LEFT + (int)(c < (u32)COLUMNS ? c : (u32)COLUMNS - 1u);
}

struct Ground { int operator()(int, int y) const { return y > 150 ? 128 : 77; } };

// Clawd holds the two markers apart: `wide` across, `s` a unit, its feet planted on row 154. It strains now one way and
// now the other, and leans after the playhead, its eyes ahead of it.
static void holder(void* canvas, u32 ms, int from, int to, int s, int wide, int playing) {
    using namespace clawd;
    static struct { int from, to; u32 at; } turned;              // the lean under way, -256 to 256
    const int middle = clawd::clamp((from + to) >> 1, LEFT + (wide >> 1), LEFT + COLUMNS - (wide >> 1));
    const u32 since = ms - turned.at;
    const int now = turned.from + (((turned.to - turned.from) * (since < 400u ? slowing((int)(since * 164u) >> 8) : 256)) >> 8);
    int want = 0;
    if (playing) {
        const int off = (playing - middle) * 4;
        want = off >= to - from ? 256 : off <= from - to ? -256 : 0;
    }
    if (want != turned.to) {
        turned.from = now;
        turned.to = want;
        turned.at = ms;
    }
    Pose pose;
    lean(pose, now, s);
    const int half = s >> 1, pull = (sine(spin(ms, 2963)) * 2 + 8192) >> 14, foot = 154;
    const int x = middle - (wide >> 1) + pose.sway, y = foot - 10 * s - pose.lift, hand = y + 4 * s;
    const int left = hand + pull - pose.tilt, right = hand - pull + pose.tilt;
    op1f_paint_box(canvas, from - 3, MIDDLE - TALL, 3, left + 2 * s - MIDDLE + TALL, LIGHT_BLUE);
    op1f_paint_box(canvas, from - 3, MIDDLE - TALL, 9, 4, LIGHT_BLUE);
    op1f_paint_box(canvas, to, MIDDLE - TALL, 3, right + 2 * s - MIDDLE + TALL, LIGHT_OCHRE);
    op1f_paint_box(canvas, to - 6, MIDDLE - TALL, 9, 4, LIGHT_OCHRE);
    if (from < x) {
        op1f_paint_box(canvas, from, left, x - from, s, ORANGE);
        op1f_paint_box(canvas, from - 5, left - half, 7, 2 * s, ORANGE);
    }
    if (to > x + wide) {
        op1f_paint_box(canvas, x + wide, right, to - x - wide, s, ORANGE);
        op1f_paint_box(canvas, to - 2, right - half, 7, 2 * s, ORANGE);
    }
    const int third = (wide * 85) >> 8;
    op1f_paint_box(canvas, x, y - pose.tilt, third, 8 * s, ORANGE);
    op1f_paint_box(canvas, x + third, y, wide - 2 * third, 8 * s, ORANGE);
    op1f_paint_box(canvas, x + wide - third, y + pose.tilt, third, 8 * s, ORANGE);
    for (int q = 1; q < 4; q += 2) {                             // the feet stay put, the legs reach up to the body
        const int top = y + 7 * s;
        op1f_paint_box(canvas, x - pose.sway + q * s, top, s, foot - top, ORANGE);
        op1f_paint_box(canvas, x - pose.sway + wide - (q + 1) * s, top, s, foot - top, ORANGE);
    }
    const bool shut = blink(ms);
    for (int i = 0; i < 2; ++i) {
        const int ex = (i ? x + wide - 3 * s : x + 2 * s) + pose.gaze_x, ey = y + (i ? pose.tilt : -pose.tilt);
        if (shut) op1f_paint_box(canvas, ex - half, ey + 3 * s, 2 * s, half, BLACK);
        else op1f_paint_box(canvas, ex, ey + 2 * s, s, 2 * s, BLACK);
    }
}

static void paint(void* canvas, u32 ms, u32 shift, u32 where, u32 how) {
    using namespace clawd;
    int value[VALUES];
    for (u32 i = 0; i < (u32)VALUES; ++i) {
        value[i] = 0;
        if (op1f_param_heard(&op1f_card_timestretch, ASK, where, i, &value[i]) != 0) value[i] = 0;
    }
    const Clip& c = clips[where & 7u];
    const u32 frames = c.frames;
    if (page.place != where || page.data != c.data || page.frames != frames || page.stereo != c.stereo) outline_begin(c, where, frames);
    const u32 heard_now = heard[where & 7u];
    if (heard_now != page.heard) { page.heard = heard_now; page.heard_ms = ms; }
    Ground ground;
    halftone(canvas, 148, 158, ground);
    const bool stretch = value[MODE] > 0, reverse = value[REVERSE] > 0;
    screen::Text tag;
    if (frames < 64u) {                                          // as render: too short to play
        op1f_paint_box(canvas, LEFT, MIDDLE, COLUMNS, 1, DIM);
        op1f_paint_box(canvas, 150, MIDDLE - 14, 180, 28, BLACK);
        centred(canvas, 240, MIDDLE - 7, drop_ticket ? "dropping..." : "no clip", WHITE, 2);
        centred(canvas, 240, 92, "lift a piece of tape, then press drop here", GREY, 1);
        Pose pose;
        pose.left = pose.right = drop_ticket ? 2 : 0;
        if (!drop_ticket) idle(pose, 1500u + (ms & 0xffffffu), 4);
        pose.eyes = drop_ticket ? HAPPY : blink(ms) ? SHUT : OPEN;
        body(canvas, 216, 114, 4, pose);
        tag.put(stretch ? "stretch" : "repitch");
    } else {
        outline_read((u32)READ_A_PICTURE);
        // The part that plays, as render takes it.
        u32 low = ((frames >> 5) * (u32)(value[START] < 0 ? 0 : value[START])) >> 10;
        u32 high = value[END] >= 32767 ? frames : ((frames >> 5) * (u32)(value[END] < 0 ? 0 : value[END])) >> 10;
        if (low > high) { const u32 t = low; low = high; high = t; }
        if (high > frames) high = frames;
        if (high - low < 64u) {
            if (low + 64u <= frames) high = low + 64u;
            else low = frames - 64u, high = frames;
        }
        const int from = column_of(low, frames), to = column_of(high - 1u, frames) + 1;
        const bool sounding = page.heard_ms && ms - page.heard_ms < 200u;
        int head = 0;
        if (sounding) {
            const u32 at = playhead[where & 7u];
            head = clawd::clamp(column_of(at < frames ? at : frames - 1u, frames), from, to - 1);
        }
        for (u32 n = 0; n < page.built; ++n) {
            const int x = LEFT + (int)n, top = MIDDLE - page.highest[n];
            const bool played = !sounding || (reverse ? x >= head : x <= head);
            op1f_paint_box(canvas, x, top, 1, page.highest[n] - page.lowest[n] + 1, x < from || x >= to ? DIM : played ? LIGHT : MID);
        }
        if (sounding) op1f_paint_box(canvas, head, MIDDLE - TALL, 1, 2 * TALL + 1, RED);
        // Stretched, Clawd grows with the part; as a tape it is big when low and small when high.
        const int semitone = value[PITCH];
        const int s = stretch || (semitone <= 12 && semitone > -12) ? 4 : semitone > 12 ? 2 : 6;
        const int wide = stretch ? clawd::clamp((((to - from) * 17 + 128) >> 8) << 2, 48, 112) : 12 * s;
        holder(canvas, ms, from, to, s, wide, head);
        tag.fixed(hundredths(frames), 2).put(" s  ").put(reverse ? "rev " : "").put(stretch ? "stretch" : "repitch");
    }
    clawd::header(canvas, "timestretch", tag.s, shift != 0, (how & (u32)OP1F_SHOWN_OFF) != 0);
    const u32 first = shift ? 4u : 0u;
    for (u32 k = 0; k < 4u; ++k) {
        screen::Text t;
        int fraction = 0;
        value_text(first + k, value[first + k], frames, t, fraction);
        clawd::slot(canvas, k, NAMES[first + k], fraction, t.s);
    }
}

// Each frame: the drop's answer when one is under way, and every slot on this engine's clip (a drop, or the clip
// the base puts back about four seconds after a start).
static void follow_clips() {
    Op1fSample got;
    if (drop_ticket) {
        const u32 place = drop_place;
        got.bytes = 0;
        if (op1f_sample_get(&op1f_card_timestretch, place, &got) == 0 && got.done == drop_ticket) {
            if (got.answer >= 0) set_clip(place, got.data, (u32)got.answer, got.stereo);
            else if (!page.drop_said) {
                page.drop_said = 1;
                op1f_log(2, "../src/main/timestretch.cpp", 1, "timestretch: the drop was refused (answer %d)", got.answer);
            }
            drop_ticket = 0;
            quiet[place] = 0;
        }
    }
    const u32 riding = op1f_riding(&op1f_card_timestretch, ASK);
    for (u32 place = 0; place < (u32)PLACES; ++place) {
        if (drop_ticket && place == drop_place) continue;
        if (!(riding & (1u << place))) {
            if (clips[place].frames) set_clip(place, 0, 0, 0);
            continue;
        }
        got.bytes = 0;
        if (op1f_sample_get(&op1f_card_timestretch, place, &got) != 0 || got.bytes < 36u) continue;
        if (got.ticket) continue;                                  // a drop under way there
        set_clip(place, got.dropped ? got.data : 0, got.dropped, got.stereo);
    }
}

extern "C" void timestretch_frame(const Op1fFrame* now) OP1F_NAMED("timestretch_frame");
extern "C" void timestretch_frame(const Op1fFrame* now) {
    if (now->bytes < (u32)FRAME_LEVEL_4) return;
    if (!page.stood) {
        if (op1f_page_stand_in(&op1f_card_timestretch, ASK, 0)) page.stood = 1;
        else if (!page.refusal_said) {
            page.refusal_said = 1;
            op1f_log(2, "../src/main/timestretch.cpp", 1, "timestretch: the base did not take its page");
        }
    }
    if (!page.mark_said) {                                          // the base-39 mark, so an older base names it
        page.mark_said = 1;
        op1f_log(0, "../src/main/timestretch.cpp", 1, "timestretch: sample drop %u", op1f_sample_1);
    }
    if (!page.twice && &op1f_extra_engine_twice != 0) page.twice = op1f_extra_engine_twice(&op1f_card_timestretch, "timestretch") ? 1u : 0u;
    follow_clips();
    const u32 how = shown_how, where = shown_where;
    if (now->page == &op1f_card_timestretch && now->canvas != 0 && (how & (u32)OP1F_SHOWN_UP) && where < (u32)PLACES)
        paint(now->canvas, now->ms | 1u, now->shift, where, how);
}
