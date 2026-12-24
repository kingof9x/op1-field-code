/* blot for the OP-1 Field: a synth engine for open-field (level 9, OS 1.7.3), in the unit's engine list (shift and
 * T1 on a synth sound). GPL-3.0-or-later with the OP-1 firmware permission (vendor/LICENSE, vendor/NOTICE).
 *
 * The sound is pcppcp's blot from op1r (custom firmware for the original OP-1): a TB-303 style saw / square into the
 * TB-303 ladder of Robin Schmidt's Open303, a decaying filter envelope and accent. It already ran at 88.2 kHz in
 * blocks of 128, as an open-field engine does, so its DSP (blot_dsp.h) runs here as it was, fed the voice block's
 * pitch and velocity.
 *
 * Values: knobs cutoff, resonance, env mod, decay; with shift wave (saw .. square), accent amount, drive. Accent is
 * played: notes of velocity 100 and up. Slide is the unit's own portamento in mono or legato play mode.
 *
 * The page: Clawd paints an ink blot: cutoff its size, resonance its arms' reach, wave their shape, drive the ink's
 * thickness, and the newest note's filter envelope swells it. */
#include "build_r6e_card.h"
#include "blot_dsp.h"
#include "clawd.h"
#include "scene_tables.h"

typedef unsigned u32;

extern "C" const Op1fCard op1f_card_blot OP1F_NAMED("op1f_card_blot");
extern "C" int op1f_extra_engine_twice(const Op1fCard* card, const char* name) OP1F_NAMED("op1f_extra_engine_twice") __attribute__((weak));

enum { VALUES = 7, FRAMES = 128, ASK = 0, FRAME_LEVEL_4 = 40, BLOCK_LEVEL_9 = 52 };
enum { CUTOFF, RESONANCE, ENVMOD, DECAY, WAVE, ACCENT, DRIVE };

struct VoiceMemory {
    ac_voice_t voice;
    u32 begun;
};

static volatile int env_seen;          /* the newest note's filter envelope, Q15, for the page */
static volatile u32 newest_owner, heard, begins, accented;   /* blocks of that note, notes begun, and whether it is accented */

extern "C" void blot_render(const Op1fVoiceBlock* now) OP1F_NAMED("blot_render");
extern "C" void blot_render(const Op1fVoiceBlock* now) {
    int* out = now->out;
    VoiceMemory* m = (VoiceMemory*)now->state;
    if (now->bytes < (u32)BLOCK_LEVEL_9 || m == 0) {
        for (u32 k = 0; k < (u32)FRAMES; ++k) out[k] = 0;
        return;
    }
    const u32 owner = now->slot * 8u + now->voice + 1u;
    if (now->events & (u32)OP1F_VOICE_FRESH) m->begun = 0;
    if (now->events & (u32)OP1F_VOICE_BEGINS) {          /* blot's note_on: the envelope from the top; phase and filter run on */
        m->voice.env = 1 << 24;
        m->voice.gate = 1;
        m->begun = 1;
        newest_owner = owner;
        begins = begins + 1u;
    }
    if (now->events & (u32)OP1F_VOICE_ENDS) m->voice.gate = 0;
    if (!m->begun) {
        for (u32 k = 0; k < (u32)FRAMES; ++k) out[k] = 0;
        return;
    }
    /* blot's eight words: the four knobs, a word blot leaves unused, then wave, accent, drive */
    int16_t params[8];
    for (u32 i = 0; i < 4u; ++i) params[i] = (int16_t)now->values[i];
    params[4] = 0;
    for (u32 i = 4; i < (u32)VALUES; ++i) params[i + 1] = (int16_t)now->values[i];
    int32_t inc[FRAMES];
    for (u32 k = 0; k < (u32)FRAMES; ++k) inc[k] = (int32_t)now->step;
    const int velocity = now->velocity >> 24;             /* MIDI's 0 to 127 */
    const int32_t vg = velocity > 0 && velocity <= 127 ? velocity * 258 : 32767;
    int16_t sound[FRAMES];
    ac_render(&m->voice, sound, params, inc, vg);
    for (u32 k = 0; k < (u32)FRAMES; ++k) out[k] = (int)sound[k] << 16;
    if (owner == newest_owner) {
        env_seen = m->voice.env >> 9;
        accented = m->voice.acc ? 1u : 0u;
        heard = heard + 1u;
    }
}

extern "C" void blot_reset(unsigned slot, unsigned voice, void* state) OP1F_NAMED("blot_reset");
extern "C" void blot_reset(unsigned slot, unsigned voice, void* state) {
    (void)slot;
    (void)voice;
    if (state == 0) return;
    u32* words = (u32*)state;
    for (u32 i = 0; i < (u32)(sizeof(VoiceMemory) / 4u); ++i) words[i] = 0;
}

/* ---------------------------------------------------------------- the page */

static volatile u32 shown_where, shown_how;
static struct { u32 stood, refusal_said, twice, heard, heard_at, begins, begun_at; } page;

extern "C" void blot_shown(unsigned where, unsigned how) OP1F_NAMED("blot_shown");
extern "C" void blot_shown(unsigned where, unsigned how) {
    shown_where = where;
    shown_how = how;
}

static const int CUTOFF_HZ[33] = {30, 36, 44, 54, 65, 80, 97, 117, 143, 173, 211, 256, 311, 378, 460, 559, 679, 825, 1003,
                                  1218, 1481, 1799, 2186, 2657, 3229, 3924, 4769, 5795, 7043, 8558, 10401, 12639, 15360};
static int across33(const int (&t)[33], int v) {
    const int i = v >> 10, f = v & 1023;
    return i >= 32 ? t[32] : t[i] + (((t[i + 1] - t[i]) * f) >> 10);
}
static int decay_ms(int v) {
    const int d = v < 0 ? 0 : v >> 11, f = v < 0 ? 0 : v & 2047;
    return ac_tau_ms[d] + (((ac_tau_ms[d + (d < 16)] - ac_tau_ms[d]) * f) >> 11);
}
static const char* const NAMES[8] = {"cutoff", "resonance", "env mod", "decay", "wave", "accent", "drive", ""};

static void value_text(u32 i, int v, screen::Text& t, int& fraction) {
    if (v < 0) v = 0;
    fraction = v >> 5;
    switch (i) {
        case CUTOFF: {
            const int hz = across33(CUTOFF_HZ, v);
            if (hz < 1000) t.put(hz).put(" hz");
            else t.fixed((hz * 41 + 2048) >> 12, 1).put(" khz");
            break;
        }
        case ENVMOD: t.fixed((v * 50 + 16384) >> 15, 1).put(" oct"); break;
        case DECAY: t.put(decay_ms(v)).put(" ms"); break;
        case WAVE:
            if (v < 330) t.put("saw");
            else if (v > 32437) t.put("square");
            else t.put((v * 100 + 16384) >> 15).put("%");
            break;
        case ACCENT: {
            const int a = v > 0 ? v : 20000;                   /* blot's own: a word of 0 plays 20000 */
            t.put((a * 100 + 16384) >> 15).put("%");
            fraction = a >> 5;
            break;
        }
        case DRIVE: t.fixed(10 + ((v * 20 + 16384) >> 15), 1).put("x"); break;
        default: t.put((v * 100 + 16384) >> 15).put("%"); break;
    }
}

/* Clawd paints an ink blot, folded down its middle. cutoff is its size, resonance how far its arms reach, wave bends
 * each arm from a saw's tooth to a square's; the note's own filter envelope swells it, as far as env mod lets it, and
 * drive thickens the ink. An accent turns its heart red. */
static void paint(void* canvas, u32 ms, u32 shift, u32 where, u32 how) {
    using namespace clawd;
    int value[VALUES];
    for (u32 i = 0; i < (u32)VALUES; ++i) {
        value[i] = 0;
        if (op1f_param_heard(&op1f_card_blot, ASK, where, i, &value[i]) != 0) value[i] = 0;
        if (value[i] < 0) value[i] = 0;
    }
    if (heard != page.heard) { page.heard = heard; page.heard_at = ms; }
    if (begins != page.begins) { page.begins = begins; page.begun_at = ms; }
    const u32 since = page.begun_at ? ms - page.begun_at : 9999u;
    const int env = page.heard_at && ms - page.heard_at < 120u ? env_seen : 0;
    const int accent = value[ACCENT] > 0 ? value[ACCENT] : 20000;
    const int red_to = accented && since < 240u ? 26 + ((accent * 108) >> 15) : 0;

    struct Floor { int operator()(int, int y) const { return y > 150 ? 141 : y > 140 ? 102 : 51; } } floor;
    halftone(canvas, 132, 158, floor);

    /* one over the blot's reach at 64 angles, straight up to straight down */
    int swell = (((env * (value[ENVMOD] >> 1)) >> 14) * 24) >> 15;
    if (accented) swell += (swell * accent) >> 17;
    const int size = 24 + ((value[CUTOFF] * 22) >> 15) + swell, reach = 1966 + (value[RESONANCE] >> 2);
    u32 over[64];
    for (int i = 0; i < 64; ++i) {
        const int u = (i * 3584 + 9830) & 65535, saw = 16384 - (u >> 1), square = u < 32768 ? 16384 : -16384;
        const int bend = saw + (((square - saw) * (value[WAVE] >> 1)) >> 14);
        const int f = 16384 + ((((reach * bend) >> 14) * 13107) >> 14) + ((sine(i * 2048 + 13107) * 1638) >> 14);
        over[i] = clawd::udiv(1u << 20, (u32)((size * f) >> 10));
    }
    static const unsigned INKS[Field::COLOURS] = {BLUE, LIGHT_BLUE, RED, RED, RED, RED};
    static const char INK[7] = ".:*o8#";
    const int thick = 819 + ((value[DRIVE] * 1280) >> 15);
    field.clear();
    for (int r = 0; r < 16; ++r)
        for (int h = 0; h < 24; ++h) {
            const int d = (int)(((u32)INK_FAR[r][h] * over[INK_ANGLE[r][h]]) >> 8);   /* 256 at the blot's edge */
            const int grain = scatter(h + 24, r);
            if (d < 256) {
                const int k = clamp((((256 - d) * thick) >> 16) + ((grain * 282 + (((256 - d) * thick) & 65535)) >> 16), 0, 5);
                const int ink = d < red_to ? 2 : k > 3 ? 1 : 0;
                field.put(24 + h, r, INK[k], ink);
                field.put(23 - h, r, INK[k], ink);
            } else if (d < 384 && scatter(h + 24, r + 40) < 23) {
                field.put(24 + h, r, grain < 128 ? '.' : 'o', 0);
                field.put(23 - h, r, grain < 128 ? '.' : 'o', 0);
            }
        }
    for (int y = 26; y < 156; y += 8) op1f_paint_box(canvas, 300, y, 1, 4, DIM);
    field.paint(canvas, 156, 26, INKS);

    /* Clawd lunges at the paper with the brush for each note, quickly there and slower back; the brush's tip goes
     * furthest. Between notes it looks about. */
    const int dab = since < 70u ? slowing(((int)since * 936) >> 8) : since < 330u ? 256 - slowing(((int)(since - 70u) * 252) >> 8) : 0;
    Pose pose;
    pose.right = NO_ARM;
    pose.eyes = blink(ms) ? SHUT : OPEN;
    pose.gaze_x = 2;
    if (dab) {
        lean(pose, dab, 6);
        pose.sway += (dab * 5) >> 8;
        pose.lift -= (dab * 7) >> 8;
    }
    idle(pose, since > 330u ? since : 0u, 6);
    body(canvas, 54, 92, 6, pose);
    const int x = 54 + pose.sway, y = 92 - pose.lift, hand = y + pose.tilt, tip = (dab * 10) >> 8;
    op1f_paint_box(canvas, x + 72, hand + 24, 6, 12, ORANGE);
    op1f_paint_box(canvas, x + 78, hand + 18, 6, 12, ORANGE);
    for (int i = 0; i < 9; ++i) op1f_paint_box(canvas, x + 72 + i * 4 + ((i * tip) >> 4), hand + 30 - i * 4 + ((i * tip) >> 3), 5, 5, OCHRE);
    const int bx = x + 107 + (tip >> 1), by = hand - 12 + tip;
    op1f_paint_box(canvas, bx, by, 8, 8, GREY);
    op1f_paint_box(canvas, bx + 6, by - 9 + (tip >> 1), 10, 11, LIGHT_BLUE);
    op1f_paint_box(canvas, bx + 12, by - 14 + tip, 7, 7, LIGHT_BLUE);
    const int hat = pose.tilt >> 1;
    op1f_paint_box(canvas, x + 18 - hat, y - 9, 36, 9, DIM);                  /* the beret */
    op1f_paint_box(canvas, x + 12, y - 3 - (pose.tilt > 0 ? pose.tilt : 0), 24, 4, DIM);
    op1f_paint_box(canvas, x + 36, y - 3 + (pose.tilt < 0 ? pose.tilt : 0), 24, 4, DIM);
    op1f_paint_box(canvas, x + 33 - hat, y - 12, 6, 3, DIM);
    op1f_paint_box(canvas, x + 3, y + 39 - pose.tilt, 6, 6, BLUE);
    op1f_paint_box(canvas, x + 54, y + 36 + pose.tilt, 3, 6, BLUE);

    clawd::header(canvas, "blot", value[WAVE] < 330 ? "saw" : value[WAVE] > 32437 ? "square" : "saw to square", shift != 0,
                  (how & (u32)OP1F_SHOWN_OFF) != 0);
    const u32 first = shift ? 4u : 0u;
    for (u32 k = 0; k < 4u; ++k) {
        const u32 i = first + k;
        if (i >= (u32)VALUES) continue;
        screen::Text t;
        int fraction = 0;
        value_text(i, value[i], t, fraction);
        clawd::slot(canvas, k, NAMES[i], fraction, t.s);
    }
}

extern "C" void blot_frame(const Op1fFrame* now) OP1F_NAMED("blot_frame");
extern "C" void blot_frame(const Op1fFrame* now) {
    if (now->bytes < (u32)FRAME_LEVEL_4) return;
    if (!page.stood) {
        if (op1f_page_stand_in(&op1f_card_blot, ASK, 0)) page.stood = 1;
        else if (!page.refusal_said) {
            page.refusal_said = 1;
            op1f_log(2, "../src/main/blot.cpp", 1, "blot: the base did not take its page");
        }
    }
    if (!page.twice && &op1f_extra_engine_twice != 0) page.twice = op1f_extra_engine_twice(&op1f_card_blot, "blot") ? 1u : 0u;
    const u32 how = shown_how, where = shown_where;
    if (now->page == &op1f_card_blot && now->canvas != 0 && (how & (u32)OP1F_SHOWN_UP)) paint(now->canvas, now->ms | 1u, now->shift, where, how);
}
