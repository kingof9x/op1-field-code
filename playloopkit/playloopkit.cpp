// playloopkit: a fully synthesized drum kit in the style of PlayLoop FM's drum voices, for open-field's drum engine
// that sounds (base 63) with more values (base 65). MIT licence, see NOTICE. Written for this pack: it takes PlayLoop's
// idea of a drum voice (an oscillator with a pitch sweep, filtered noise, an envelope, drive) and none of its code.
//
// What the owner meets: `playloop kit` in the drum engine list (shift + T1 on a drum sound playing the drum sampler).
// The 24 keys are four types of six sounds: keys 1-6 kicks, 7-12 snares, 13-18 hats, 19-24 percussion (KIT below).
// Each key's own drum-sampler settings steer its sound: pitch -> tune, fade -> snap (above its middle), gain and pan as
// usual. Start and end are left alone: on the unit they are the key's slice of the kit's sample, not knobs with a
// middle, so a real kit would push every key's sound off its design. Velocity is the accent. Closed and pedal hats cut the open hat on the same drum sound.
// Each key also keeps two values of its own, saved with the sound (base 65's more values): crush (fewer bits and a
// lower rate, for a crunchier sound) and decay (how long it rings, 50 as designed).
// T1 shows the kit as a grid with the struck sound lit and its tune, decay and snap. Hold shift on that page:
// the blue knob turns the struck key's crush and the ochre knob its decay.
//
// Audio-thread rules (docs/level-9.md): no float, no 64-bit multiply, no division, no calls (everything the render
// uses is forced inline), no logging, under 1 KiB of stack. Shared with the frame function only through single words.

#include "build_r6e_card.h"
#include "playloopkit_tables.h"

typedef unsigned int u32;
typedef unsigned char u8;

#ifdef _MSC_VER                                     // the host test, built by Microsoft's compiler
#define INLINE static __forceinline
#else
#define INLINE static inline __attribute__((always_inline))
#endif

extern "C" const Op1fCard op1f_card_playloopkit OP1F_NAMED("op1f_card_playloopkit");

enum { FRAMES = 128, SUB = 32, SUBS = FRAMES / SUB, KEYS = 24, ASK = 0, FRAME_LEVEL_4 = 40, SLOTS = 8 };
enum { CRUSH0 = 0, DECAY0 = 24, MORE = 48, VALUE_HIGH = 100 };  // the more values: crush 1-24, then decay 1-24
enum { KICK, SNARE, RIM, CLAP, TOM, METAL, BELL };
enum { F_CHOKER = 2, F_CHOKED = 4 };                             // per-sound flags

// A pitch step a frame at 88,200 frames a second, a whole cycle 2^32 (folded by the compiler: no float at run time).
#define STEP(hz) ((u32)((hz) * 4294967296.0 / 88200.0))
// A 16 x 16 bit multiply, which the Blackfin does in one instruction. Both sides must fit in a short.
#define MUL16(a, b) ((int)(short)(a) * (int)(short)(b))
#define Q(x) ((short)((x) * 32767.0))
#define SCALE(x) ((u32)((x) * 4096.0))
#define DRIVE(x) ((short)((x) * 4096.0))

// ---------------------------------------------------------------------------------------------------- the kit

struct Drum {
    char name[12];
    u8 family, flags;
    u8 amp_i, b_i, c_i;      // envelope half-lives as DECAY_Q16 indexes: amp, second (pitch/noise/burst), third
    u8 cut;                  // filter cutoff as a CUTOFF_Q15 index
    short q;                 // filter damping, Q15 (lower rings more)
    short lvl_a, lvl_b;      // the two parts' levels, Q15
    short lvl_c;             // a third part (click, bandpass mix), Q15
    u32 inc_a, inc_b;        // oscillator steps (metal: inc_a is the cluster's scale, Q12)
    u32 sweep;               // extra step at the start of a pitch sweep (kick, tom); for a snare the drop
    u32 gap;                 // clap: frames between bursts
    short drive;             // Q12: 4096 clean, more saturates (a soft clip)
};

// Six metallic square oscillators, inharmonic on purpose, times each sound's scale.
static const u32 METAL_HZ[6] = {STEP(263.0), STEP(400.0), STEP(474.0), STEP(587.0), STEP(711.0), STEP(845.0)};

static const Drum KIT[KEYS] = {
//    name           family flags     amp b   c   cut q        lvl_a  lvl_b  lvl_c  inc_a         inc_b        sweep          gap  drive
    // kicks: keys 1-6
    {"kick",         KICK,  0,        65, 44, 14, 0,  0,       18000, 0,     5000,  STEP(52.0),   0,           STEP(158.0),   0,   DRIVE(1.0)},
    {"long kick",    KICK,  0,        76, 48, 14, 0,  0,       18000, 0,     4000,  STEP(48.0),   0,           STEP(140.0),   0,   DRIVE(1.0)},
    {"zap kick",     KICK,  0,        62, 26, 10, 0,  0,       17000, 0,     2500,  STEP(50.0),   0,           STEP(1300.0),  0,   DRIVE(1.2)},
    {"sub kick",     KICK,  0,        82, 52, 14, 0,  0,       19000, 0,     1000,  STEP(40.0),   0,           STEP(60.0),    0,   DRIVE(1.0)},
    {"punch kick",   KICK,  0,        58, 40, 16, 0,  0,       18000, 0,     9000,  STEP(60.0),   0,           STEP(230.0),   0,   DRIVE(1.6)},
    {"dirty kick",   KICK,  0,        66, 44, 15, 0,  0,       17000, 0,     6000,  STEP(52.0),   0,           STEP(170.0),   0,   DRIVE(3.0)},
    // snares: keys 7-12
    {"snare",        SNARE, 0,        54, 60, 40, 52, Q(0.7),  11000, 9000,  0,     STEP(185.0),  STEP(330.0), STEP(40.0),    0,   DRIVE(1.0)},
    {"clap",         CLAP,  0,        60, 24, 0,  38, Q(0.45), 14000, 20000, 0,     0,            0,           0,             950, DRIVE(1.0)},
    {"rim",          RIM,   0,        31, 0,  12, 50, Q(0.6),  20000, 0,     5000,  STEP(480.0),  STEP(1650.0),0,             0,   DRIVE(1.0)},
    {"dirty snare",  SNARE, 0,        56, 62, 40, 50, Q(0.7),  10000, 11000, 0,     STEP(180.0),  STEP(320.0), STEP(40.0),    0,   DRIVE(2.8)},
    {"tight snare",  SNARE, 0,        49, 54, 36, 56, Q(0.7),  11000, 9500,  0,     STEP(220.0),  STEP(392.0), STEP(50.0),    0,   DRIVE(1.0)},
    {"noise snare",  SNARE, 0,        52, 68, 40, 50, Q(0.7),  4000,  14000, 0,     STEP(200.0),  STEP(350.0), STEP(30.0),    0,   DRIVE(1.0)},
    // hats: keys 13-18
    {"closed hat",   METAL, F_CHOKER, 44, 0,  0,  62, Q(0.7),  9000,  7000,  Q(0.5),SCALE(1.5),   0,           0,             0,   DRIVE(1.0)},
    {"open hat",     METAL, F_CHOKED, 71, 0,  0,  62, Q(0.7),  9000,  7000,  Q(0.5),SCALE(1.5),   0,           0,             0,   DRIVE(1.0)},
    {"shaker",       METAL, 0,        42, 0,  0,  66, Q(0.8),  0,     9000,  Q(0.2),SCALE(1.5),   0,           0,             0,   DRIVE(1.0)},
    {"ride",         METAL, 0,        82, 0,  0,  58, Q(0.6),  14000, 4000,  Q(0.8),SCALE(1.25),  0,           0,             0,   DRIVE(1.0)},
    {"pedal hat",    METAL, F_CHOKER, 38, 0,  0,  63, Q(0.7),  8000,  6500,  Q(0.4),SCALE(1.5),   0,           0,             0,   DRIVE(1.0)},
    {"crash",        METAL, 0,        86, 0,  0,  56, Q(0.8),  6000,  10500, Q(0.3),SCALE(1.15),  0,           0,             0,   DRIVE(1.0)},
    // percussion: keys 19-24
    {"cowbell",      BELL,  0,        58, 0,  12, 35, Q(0.35), 20000, 0,     2000,  STEP(540.0),  STEP(800.0), 0,             0,   DRIVE(1.0)},
    {"conga",        TOM,   0,        55, 30, 40, 50, Q(0.9),  17000, 2000,  0,     STEP(330.0),  0,           STEP(40.0),    0,   DRIVE(1.0)},
    {"zap",          KICK,  0,        52, 28, 10, 0,  0,       15000, 0,     0,     STEP(300.0),  0,           STEP(2400.0),  0,   DRIVE(1.0)},
    {"clave",        TOM,   0,        30, 0,  20, 70, Q(0.9),  17000, 0,     0,     STEP(2500.0), 0,           0,             0,   DRIVE(1.0)},
    {"tom",          TOM,   0,        70, 50, 44, 49, Q(0.9),  17000, 3500,  0,     STEP(140.0),  0,           STEP(56.0),    0,   DRIVE(1.0)},
    {"wood block",   TOM,   0,        36, 20, 24, 70, Q(0.9),  17000, 1500,  0,     STEP(1100.0), 0,           STEP(60.0),    0,   DRIVE(1.0)},
};

// ---------------------------------------------------------------------------------------------------- a voice

struct Env { u32 level; int cur, d, tgt; };  // level Q31; cur Q15, moved by d each frame from tgt toward the next one

struct Voice {
    u32 sounding, drum, family, t, cutting, choke_seen, blocks, seed;
    u32 ph[6], inc[6];
    u32 sweep, burst_next, bursts;
    Env a, b, c;
    int lo, bd, last;
    int acc, amp;
    int held, hold_left;     // crush: the sample held and the frames it is held for still
};
enum { VOICE_BYTES = 256 };
static_assert(sizeof(Voice) <= VOICE_BYTES, "the memory the recipe declares a voice");

// Shared with the frame function and between voices, all single words.
static volatile u32 g_chokes[SLOTS];          // count of closed-hat strikes on each drum sound
static volatile u32 g_page_key[SLOTS];        // last key struck on each drum sound, plus one (0: none yet)
static volatile int g_page_val[SLOTS][4];     // its pitch, start, end and fade words at that time

INLINE int sine(u32 phase) {                  // a parabola sine, about -32767 to 32767
    int x = (int)phase >> 17;                 // -16384 .. 16383
    int a = x < 0 ? -x : x;
    int y = MUL16(x, 16384 - a) >> 11;
    return y > 32767 ? 32767 : y;
}

INLINE int tri(u32 phase) {                   // a triangle, -32768 .. 32766
    int x = (int)phase >> 16;
    int a = x < 0 ? -x : x;
    return (a << 1) - 32768;
}

INLINE int noise(u32* seed) {                 // 32-bit xorshift, -16384 .. 16383
    u32 s = *seed;
    s ^= s << 13; s ^= s >> 17; s ^= s << 5;
    *seed = s;
    return (int)s >> 17;
}

INLINE int clamp15(int x) { return x > 32767 ? 32767 : x < -32767 ? -32767 : x; }
INLINE int clampi(int x, int lo, int hi) { return x < lo ? lo : x > hi ? hi : x; }

INLINE void env_start(Env* e) { e->level = 0x7fff0000u; e->cur = e->tgt = 32767; e->d = 0; }
INLINE void env_step(Env* e, u32 coef) {      // the next 32 frames: ramp from the last step's level toward the next
    u32 lv = (e->level >> 16) * coef;
    e->level = lv;
    e->cur = e->tgt;
    e->tgt = (int)(lv >> 16);
    int diff = e->tgt - e->cur;
    e->d = (diff + (diff < 0 ? 31 : 0)) >> 5; // toward zero: never past the target
}
INLINE u32 tuned(u32 inc, u32 step) { return (inc >> 8) * (step >> 19); }   // step 2^27: unchanged

INLINE void begin(Voice* v, const Op1fDrumVoiceBlock* now) {
    u32 key = now->key < (u32)KEYS ? now->key : (u32)KEYS - 1u;
    const Drum* d = &KIT[key];
    u32 step = now->step ? now->step : (1u << 27);
    if (step < (1u << 25)) step = 1u << 25;   // two octaves down at most
    if (step > (1u << 29)) step = 1u << 29;   // two octaves up at most
    v->sounding = 1;
    v->drum = key;
    v->family = d->family;
    v->t = 0;
    v->cutting = 0;
    v->blocks = 0;
    v->seed = 0x9e3779b9u ^ (key * 0x85ebca6bu) ^ ((u32)now->voice << 7);
    v->lo = v->bd = v->last = 0;
    v->held = 0;
    v->hold_left = 0;
    for (u32 i = 0; i < 6u; ++i) v->ph[i] = 0;
    int acc = now->velocity >> 16;            // 0 .. about 32,512
    if (acc <= 0 || acc > 32767) acc = 32767;
    v->amp = 13107 + (MUL16(acc >> 1, 19660) >> 14);   // 0.4 .. 1.0 of full: the accent's loudness
    v->acc = acc;
    v->inc[0] = tuned(d->inc_a, step);
    v->inc[1] = tuned(d->inc_b, step);
    v->sweep = tuned(d->sweep, step);
    if (d->family == METAL) {
        for (u32 i = 0; i < 6u; ++i) v->inc[i] = tuned((METAL_HZ[i] >> 12) * d->inc_a, step);
    }
    v->bursts = 0;
    v->burst_next = 0;
    env_start(&v->a);
    env_start(&v->b);
    env_start(&v->c);
    if (d->family == CLAP) {                  // the tail waits for the bursts; the first burst is now
        v->a.level = 0; v->a.cur = v->a.tgt = 0;
        v->bursts = 1;
        v->burst_next = d->gap;
    }
    if (d->flags & F_CHOKER) g_chokes[now->slot & 7u] = g_chokes[now->slot & 7u] + 1u;
    v->choke_seen = g_chokes[now->slot & 7u];
    if (now->values) {
        g_page_val[now->slot & 7u][0] = now->values[0];
        g_page_val[now->slot & 7u][1] = now->values[1];
        g_page_val[now->slot & 7u][2] = now->values[2];
        g_page_val[now->slot & 7u][3] = now->values[6];
    }
    g_page_key[now->slot & 7u] = key + 1u;
}

// The knob words as offsets: -16 .. 15 table steps around the designed sound (the knob's middle).
INLINE int knob_steps(int word) { return ((word >> 23) - 128) >> 3; }

extern "C" unsigned playloopkit_render(const Op1fDrumVoiceBlock* now) OP1F_NAMED("playloopkit_render");
extern "C" unsigned playloopkit_render(const Op1fDrumVoiceBlock* now) {
    int* out = now->out;
    Voice* v = (Voice*)now->state;
    if (v == 0 || now->bytes < sizeof(Op1fDrumVoiceBlock) || now->frames != (u32)FRAMES) {
        u32 n = now->frames <= (u32)FRAMES ? now->frames * 2u : (u32)FRAMES * 2u;
        for (u32 k = 0; k < n; ++k) out[k] = 0;
        return 0;
    }
    if (now->events & (u32)OP1F_VOICE_FRESH) v->sounding = 0;
    if (now->events & (u32)OP1F_VOICE_BEGINS) begin(v, now);
    if (now->events & (u32)OP1F_VOICE_CUT) v->cutting = 1;
    if (!v->sounding) {
        for (u32 k = 0; k < (u32)FRAMES * 2u; ++k) out[k] = 0;
        return 0;
    }
    const Drum* d = &KIT[v->drum];
    u32 slot = now->slot & 7u;
    if ((d->flags & F_CHOKED) && v->blocks > 0 && g_chokes[slot] != v->choke_seen) v->cutting = 1;
    v->blocks++;

    // The key's settings this block (with its LFO applied).
    static const int MIDDLE[8] = {0, 0x40000000, 0x40000000, 0, 0, 0x40000000, 0x40000000, 0x40000000};
    const int* w = now->values ? now->values : MIDDLE;
    if (now->values && g_page_key[slot] == v->drum + 1u) {        // the page follows the key while it sounds
        g_page_val[slot][0] = w[0]; g_page_val[slot][1] = w[1]; g_page_val[slot][2] = w[2]; g_page_val[slot][3] = w[6];
    }
    int semis = w[0] >> 25;                                       // the key's pitch in semitones
    int tone = 0;                                                 // as designed (the end is the key's slice, not a knob)
    int fade = w[6] >> 16;                                        // fade: snap, Q14. At or below the knob's middle (a
    int snap = fade > 16384 ? fade : 16384;                       // kit's own fade, often 0) as designed; above, up to 2x
    int gain = (w[7] >> 16) < 0 ? 0 : (w[7] >> 16);               // Q14: 16384 = unity
    int pan = (w[5] >> 16) < 0 ? 0 : (w[5] >> 16);
    int pl = clampi((32767 - pan) << 1, 0, 32767);
    int pr = clampi(pan << 1, 0, 32767);
    int gl = MUL16(gain, pl) >> 15;                               // Q14
    int gr = MUL16(gain, pr) >> 15;
    int acc = v->acc;
    int bright = (acc >> 12) - 4;                                 // accent: -4 .. +3 filter steps (half an octave)

    // Crush, from the key's own more value: 0 clean, 100 the crunchiest (12 bits fewer, a quarter of the rate).
    u32 more_count = 0;
    const int* more = op1f_more_of_drum_voice(now, &more_count);
    int crush = (more && more_count > v->drum) ? clampi(more[v->drum], 0, VALUE_HIGH) : 0;
    // Decay, the key's own more value: 0 .. 100, 50 as designed, -16 .. +16 table steps (no division: 328 / 1024 ~ 0.32).
    int decay_value = (more && more_count > (u32)DECAY0 + v->drum) ? clampi(more[DECAY0 + v->drum], 0, VALUE_HIGH) : 50;
    int decay = ((decay_value * 328) >> 10) - 16;
    int crush_mask = ~((1 << ((crush * 31) >> 8)) - 1);           // bits dropped: 0 .. 12
    int hold = 1 + (crush >> 5);                                  // frames a sample is held: 1 .. 4
    int drive = d->drive;

    // Envelope speeds.
    u32 ca = DECAY_Q16[clampi((int)d->amp_i + decay, 0, 127)];
    u32 cb = DECAY_Q16[clampi((int)d->b_i + (v->family == SNARE ? decay : 0), 0, 127)];
    u32 cc = DECAY_Q16[d->c_i];
    if (v->cutting) { ca = DECAY_Q16[8]; cb = DECAY_Q16[8]; cc = DECAY_Q16[8]; }   // gone within a block or two

    // Filter.
    int cut = (int)d->cut + tone + bright;
    if (v->family == CLAP || v->family == METAL || v->family == BELL) cut += (semis * 171) >> 8;   // follows the tune
    int f = CUTOFF_Q15[clampi(cut, 0, 95)];
    int q = d->q;

    // Levels this block, Q15, with the accent's loudness.
    int la = MUL16(d->lvl_a >> 1, v->amp) >> 14;
    int lb = MUL16(d->lvl_b >> 1, v->amp) >> 14;
    int lc = MUL16(d->lvl_c >> 1, v->amp) >> 14;
    switch (v->family) {                                          // snap scales one part of each sound
        case KICK: case RIM: case BELL: lc = clamp15(MUL16(lc >> 1, snap >> 1) >> 12); lc = clamp15(MUL16(lc, 16384 + (acc >> 1)) >> 14); break;
        case SNARE: case TOM: case CLAP: lb = clamp15(MUL16(lb >> 1, snap >> 1) >> 12); break;
        default:                                                  // metal: the oscillators' share, or the noise's
            if (d->lvl_a) la = clamp15(MUL16(la >> 1, snap >> 1) >> 12);
            else lb = clamp15(MUL16(lb >> 1, snap >> 1) >> 12);
            break;
    }
    int sweep_hi = (int)(v->sweep >> 15);
    if (v->family == KICK) {                                      // tone: sweep depth, 0 .. 2x; accent adds a little
        int depth = clampi(16384 + (tone << 10) + (acc >> 4), 0, 32767);
        sweep_hi = MUL16(sweep_hi, depth) >> 14;
    }
    int bp_mix = d->lvl_c;                                        // metal: how much of the bandpass is mixed in

    int buf[SUB];
    int* o = out;
    for (u32 sb = 0; sb < (u32)SUBS; ++sb) {
        if (v->family == CLAP && v->bursts && v->t >= v->burst_next) {   // the next burst, then the tail
            if (v->bursts < 3u) { env_start(&v->b); v->burst_next += d->gap; v->bursts++; }
            else { env_start(&v->b); env_start(&v->a); v->a.cur = v->a.tgt = 0; v->bursts = 0; }
        }
        env_step(&v->a, ca);
        env_step(&v->b, cb);
        env_step(&v->c, cc);
        int ea = v->a.cur, eb = v->b.cur, ec = v->c.cur;
        int da = v->a.d, db = v->b.d, dc = v->c.d;
        int lo = v->lo, bd = v->bd, last = v->last;
        u32 seed = v->seed;
        switch (v->family) {
            case KICK: {                                          // a sine with a pitch sweep and a click
                u32 ph = v->ph[0], base = v->inc[0];
                for (u32 k = 0; k < (u32)SUB; ++k) {
                    ph += base + (u32)MUL16(sweep_hi, eb);
                    int s = sine(ph);
                    int n = noise(&seed);
                    int click = (n - last); last = n;             // the noise's high end
                    buf[k] = (MUL16(MUL16(s, ea) >> 15, la) >> 15) + (MUL16(MUL16(click, ec) >> 15, lc) >> 15);
                    ea += da; eb += db; ec += dc;
                }
                v->ph[0] = ph;
                break;
            }
            case SNARE: {                                         // two tuned tones and highpassed noise
                u32 p0 = v->ph[0], p1 = v->ph[1], i0 = v->inc[0], i1 = v->inc[1];
                int sw = sweep_hi;
                for (u32 k = 0; k < (u32)SUB; ++k) {
                    u32 bend = (u32)MUL16(sw, ec);
                    p0 += i0 + bend;
                    p1 += i1 + bend + (bend >> 1);
                    int body = (sine(p0) >> 1) + ((tri(p1) >> 2) + (tri(p1) >> 3));
                    int n = noise(&seed);
                    lo += MUL16(f, bd) >> 15;
                    int hp = n - lo - (MUL16(q, bd) >> 15);
                    bd = clamp15(bd + (MUL16(f, clamp15(hp)) >> 15));
                    buf[k] = (MUL16(MUL16(body, ea) >> 15, la) >> 15) + (MUL16(MUL16(clamp15(hp), eb) >> 15, lb) >> 14);
                    ea += da; eb += db; ec += dc;
                }
                v->ph[0] = p0; v->ph[1] = p1;
                break;
            }
            case RIM: case BELL: {                                // two squares: highpassed (rim) or bandpassed (bell)
                u32 p0 = v->ph[0], p1 = v->ph[1], i0 = v->inc[0], i1 = v->inc[1];
                int is_bell = v->family == BELL;
                for (u32 k = 0; k < (u32)SUB; ++k) {
                    p0 += i0; p1 += i1;
                    int in = (int)(((p0 >> 31) + (p1 >> 31)) * 8192u) - 8192;   // -8192 .. 8192
                    int n = noise(&seed);
                    int click = MUL16(n - last, ec) >> 15; last = n;
                    lo += MUL16(f, bd) >> 15;
                    int hp = clamp15(in - lo - (MUL16(q, bd) >> 15));
                    bd = clamp15(bd + (MUL16(f, hp) >> 15));
                    int body = is_bell ? bd : hp;
                    buf[k] = (MUL16(MUL16(body, ea) >> 15, la) >> 14) + (MUL16(click, lc) >> 15);
                    ea += da; eb += db; ec += dc;
                }
                v->ph[0] = p0; v->ph[1] = p1;
                break;
            }
            case CLAP: {                                          // bandpassed noise in three bursts, then a tail
                for (u32 k = 0; k < (u32)SUB; ++k) {
                    int n = noise(&seed) >> 1;
                    lo += MUL16(f, bd) >> 15;
                    int hp = clamp15(n - lo - (MUL16(q, bd) >> 15));
                    bd = clamp15(bd + (MUL16(f, hp) >> 15));
                    int env = (MUL16(eb, lb) >> 15) + (MUL16(ea, la) >> 15);
                    buf[k] = MUL16(bd, clamp15(env)) >> 13;
                    ea += da; eb += db; ec += dc;
                }
                break;
            }
            case TOM: {                                           // a swept sine and lowpassed noise (the skin)
                u32 ph = v->ph[0], base = v->inc[0];
                for (u32 k = 0; k < (u32)SUB; ++k) {
                    ph += base + (u32)MUL16(sweep_hi, eb);
                    int s = sine(ph);
                    int n = noise(&seed);
                    lo += MUL16(f, bd) >> 15;
                    int hp = clamp15(n - lo - (MUL16(q, bd) >> 15));
                    bd = clamp15(bd + (MUL16(f, hp) >> 15));
                    buf[k] = (MUL16(MUL16(s, ea) >> 15, la) >> 15) + (MUL16(MUL16(clamp15(lo), ec) >> 15, lb) >> 14);
                    ea += da; eb += db; ec += dc;
                }
                v->ph[0] = ph;
                lo = clamp15(lo);
                break;
            }
            default: {                                            // METAL: hats, ride, crash, shaker
                u32 p0 = v->ph[0], p1 = v->ph[1], p2 = v->ph[2], p3 = v->ph[3], p4 = v->ph[4], p5 = v->ph[5];
                u32 i0 = v->inc[0], i1 = v->inc[1], i2 = v->inc[2], i3 = v->inc[3], i4 = v->inc[4], i5 = v->inc[5];
                for (u32 k = 0; k < (u32)SUB; ++k) {
                    p0 += i0; p1 += i1; p2 += i2; p3 += i3; p4 += i4; p5 += i5;
                    u32 count = (p0 >> 31) + (p1 >> 31) + (p2 >> 31) + (p3 >> 31) + (p4 >> 31) + (p5 >> 31);
                    int metal = (int)(count * 5461u) - 16383;     // six squares summed, -16383 .. 16383
                    int n = noise(&seed);
                    int in = (MUL16(metal, la) >> 15) + (MUL16(n, lb) >> 14);
                    lo += MUL16(f, bd) >> 15;
                    int hp = clamp15(in - lo - (MUL16(q, bd) >> 15));
                    bd = clamp15(bd + (MUL16(f, hp) >> 15));
                    int y = clamp15(hp + (MUL16(bd, bp_mix) >> 15));
                    buf[k] = MUL16(y, ea) >> 15;
                    ea += da;
                }
                v->ph[0] = p0; v->ph[1] = p1; v->ph[2] = p2; v->ph[3] = p3; v->ph[4] = p4; v->ph[5] = p5;
                break;
            }
        }
        // Drive, crush, then gain and pan, for every sound alike.
        int held = v->held, hold_left = v->hold_left;
        for (u32 k = 0; k < (u32)SUB; ++k) {
            int y = clamp15(buf[k]);
            if (drive != 4096) {                                  // a soft clip: x - x^3/3 (at most two thirds of full)
                int x = clamp15((y * drive) >> 12);
                int c = MUL16(MUL16(x, x) >> 15, x) >> 15;
                y = x - (MUL16(c, 10923) >> 15);
            }
            if (crush) {
                if (--hold_left <= 0) { held = y & crush_mask; hold_left = hold; }
                y = held;
            }
            o[0] = clamp15(MUL16(y, gl) >> 14) << 16;
            o[1] = clamp15(MUL16(y, gr) >> 14) << 16;
            o += 2;
        }
        v->held = held; v->hold_left = hold_left;
        v->a.cur = ea; v->b.cur = eb; v->c.cur = ec;
        v->lo = clamp15(lo); v->bd = bd; v->last = last;
        v->seed = seed;
        v->t += (u32)SUB;
    }
    const u32 QUIET = 1u << 18;                                   // about -78 dB
    u32 alive;
    if (v->family == SNARE) alive = v->a.level > QUIET || v->b.level > QUIET;
    else if (v->family == CLAP) alive = v->a.level > QUIET || v->b.level > QUIET || v->bursts != 0;
    else alive = v->a.level > QUIET;
    if (v->t > 88200u * 8u) alive = 0;                             // never longer than 8 seconds
    if (!alive) v->sounding = 0;
    return alive;
}

// ---------------------------------------------------------------------------------------------------- the page

// The OP-1 Field's own palette: its knobs are blue, ochre, grey and red.
static const unsigned WHITE = OP1F_COLOUR(0xff, 0xff, 0xff);
static const unsigned GREY = OP1F_COLOUR(0xa2, 0xa4, 0xa6);
static const unsigned DIM = OP1F_COLOUR(0x5a, 0x5e, 0x63);
static const unsigned DARK = OP1F_COLOUR(0x37, 0x3d, 0x42);
static const unsigned COLOURS[4] = {OP1F_COLOUR(0x3c, 0x60, 0x87), OP1F_COLOUR(0x8a, 0x65, 0x3c),
                                    OP1F_COLOUR(0xa2, 0xa4, 0xa6), OP1F_COLOUR(0xe5, 0x28, 0x17)};
static const int MIDDLES[4] = {60, 180, 300, 420};
static const char LABELS[4][6] = {"tune", "decay", "", "snap"};
static const char SHIFT_LABELS[4][6] = {"crush", "decay", "", ""};
static const char TYPES[4][6] = {"kick", "snare", "hat", "perc"};

static volatile u32 shown_where, shown_how;
static volatile int turned[2];                // knob turns taken on the page with shift (blue, ochre), 1024 a step
static int applied[2];                        // how much of them the frame function has set
static u32 stood, refusal_said;

extern "C" void playloopkit_shown(unsigned where, unsigned how) OP1F_NAMED("playloopkit_shown");
extern "C" void playloopkit_shown(unsigned where, unsigned how) {
    shown_where = where;
    shown_how = how;
}

// Shift and the blue or ochre knob on this page: the struck key's crush or decay. Everything else goes on to the
// drum sampler's page, as it would without the pack (its knobs set the key's pitch, start, end and fade).
extern "C" int playloopkit_input(const Op1fInput* e) OP1F_NAMED("playloopkit_input");
extern "C" int playloopkit_input(const Op1fInput* e) {
    if (e->what != (unsigned)OP1F_TURN || !e->shift || !e->mine || e->key > 1u) return 0;
    turned[e->key] = turned[e->key] + e->turn;
    return 1;
}

static u32 put_number(char* out, int n, int sign) {
    u32 at = 0;
    if (n < 0) { out[at++] = '-'; n = -n; }
    else if (sign && n > 0) out[at++] = '+';
    char digits[12];
    u32 d = 0, u = (u32)n;
    do {                                                  // by subtraction: nothing is divided
        u32 tens = 0;
        while (u >= 10u) { u -= 10u; ++tens; }
        digits[d++] = (char)('0' + u);
        u = tens;
    } while (u && d < 11u);
    while (d) out[at++] = digits[--d];
    out[at] = 0;
    return at;
}

static void centred(void* canvas, int middle, int y, const char* text, unsigned colour, int scale) {
    int n = 0;
    while (text[n]) ++n;
    op1f_paint_text(canvas, middle - (((6 * n - 1) * scale) >> 1), y, text, colour, scale);
}

static int percent(int word) {                            // 0 .. 100, 50 at the knob's middle
    int x = word >> 16;
    if (x < 0) x = 0;
    return (x * 100) >> 15;
}

static void paint(void* canvas, u32 where, u32 how, u32 shift) {
    u32 slot = (where - (u32)OP1F_PLACE_DRUM) & 7u;
    u32 key = g_page_key[slot];
    char text[16];
    op1f_paint_text(canvas, 8, 2, "playloop kit", WHITE, 1);
    if (how & (u32)OP1F_SHOWN_OFF) centred(canvas, 240, 2, "switched off", COLOURS[3], 1);
    if (key >= 1u && key <= (u32)KEYS) {
        text[0] = 'k'; text[1] = 'e'; text[2] = 'y'; text[3] = ' ';
        put_number(text + 4, (int)key, 0);
        int n = 0;
        while (text[n]) ++n;
        op1f_paint_text(canvas, 472 - (6 * n - 1), 2, text, GREY, 1);
    }
    for (u32 c = 0; c < 4u; ++c) {                        // the kit: a column a type, six sounds each
        int x0 = (int)c * 120;
        centred(canvas, x0 + 60, 16, TYPES[c], COLOURS[c], 1);
        for (u32 r = 0; r < 6u; ++r) {
            u32 k = c * 6u + r;
            int y = 30 + (int)r * 14;
            if (key == k + 1u) {
                op1f_paint_box(canvas, x0 + 6, y - 3, 108, 13, COLOURS[c]);
                centred(canvas, x0 + 60, y, KIT[k].name, WHITE, 1);
            } else {
                centred(canvas, x0 + 60, y, KIT[k].name, GREY, 1);
            }
        }
    }
    op1f_paint_box(canvas, 16, 116, 448, 1, DARK);
    if (key == 0 || key > (u32)KEYS) {
        centred(canvas, 240, 126, "strike a key", GREY, 2);
        return;
    }
    if (!shift) {
        for (u32 i = 0; i < 4u; ++i) {
            int word = g_page_val[slot][i];
            if (i == 2) continue;                         // tone is as designed: nothing to show
            if (i == 0) put_number(text, word >> 25, 1);
            else if (i == 1) {                            // the key's own decay
                int value = 50;
                op1f_more_get(&op1f_card_playloopkit, ASK, where, (u32)DECAY0 + key - 1u, &value);
                put_number(text, value, 0);
            }
            else put_number(text, percent(word), 0);
            centred(canvas, MIDDLES[i], 124, text, COLOURS[i], 2);
            centred(canvas, MIDDLES[i], 144, LABELS[i], GREY, 1);
        }
        return;
    }
    for (u32 i = 0; i < 2u; ++i) {                        // shift: the struck key's crush and decay
        int value = 0;
        u32 index = (i == 0 ? (u32)CRUSH0 : (u32)DECAY0) + key - 1u;
        if (op1f_more_get(&op1f_card_playloopkit, ASK, where, index, &value) == 0) put_number(text, value, 0);
        else { text[0] = '-'; text[1] = 0; }
        centred(canvas, MIDDLES[i], 124, text, COLOURS[i], 2);
        centred(canvas, MIDDLES[i], 144, SHIFT_LABELS[i], GREY, 1);
    }
}

// The turns the input function took, set as the struck key's values (op1f_more_set: from the frame function only).
static void apply_turns(u32 where) {
    for (u32 i = 0; i < 2u; ++i) {
        int raw = turned[i] - applied[i];
        int steps = raw >> 10;                            // 1024 a step; a part of a step waits for the rest
        if (steps == 0) continue;
        applied[i] += steps << 10;
        u32 key = g_page_key[(where - (u32)OP1F_PLACE_DRUM) & 7u];
        if (key == 0 || key > (u32)KEYS) continue;        // nothing struck yet: the turn is dropped
        u32 index = (i == 0 ? (u32)CRUSH0 : (u32)DECAY0) + key - 1u;
        int value = 0;
        if (op1f_more_get(&op1f_card_playloopkit, ASK, where, index, &value) != 0) continue;
        op1f_more_set(&op1f_card_playloopkit, ASK, where, index, clampi(value + steps * 2, 0, VALUE_HIGH));   // 2 a step: 50 steps end to end
    }
}

extern "C" void playloopkit_frame(const Op1fFrame* now) OP1F_NAMED("playloopkit_frame");
extern "C" void playloopkit_frame(const Op1fFrame* now) {
    if (now->bytes < (u32)FRAME_LEVEL_4) return;
    if (!stood) {                                         // the base's blank page, to paint on
        if (op1f_page_stand_in(&op1f_card_playloopkit, ASK, 0)) stood = 1;
        else if (!refusal_said) {
            refusal_said = 1;
            op1f_log(2, "../src/main/playloopkit.cpp", 1, "playloop kit: the base did not take its page; T1 shows the base's blank page with its name");
        }
    }
    u32 how = shown_how, where = shown_where;
    if (where < (u32)OP1F_PLACE_DRUM || where >= (u32)OP1F_PLACE_DRUM + 8u) return;
    apply_turns(where);
    if (now->page == &op1f_card_playloopkit && now->canvas != 0 && (how & (u32)OP1F_SHOWN_UP))
        paint(now->canvas, where, how, now->shift);
}
