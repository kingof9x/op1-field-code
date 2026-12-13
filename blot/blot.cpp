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
 * The page: the oscillator on the left, morphing from saw to square with wave, and the filter envelope on the right,
 * shorter with decay, a dot riding it as the newest note plays. */
#include "build_r6e_card.h"
#include "blot_dsp.h"
#include "screen.h"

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
static volatile u32 newest_owner;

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
    if (owner == newest_owner) env_seen = m->voice.env >> 9;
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
static struct { u32 stood, refusal_said, twice; } page;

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

static void paint(void* canvas, u32 shift, u32 where, u32 how) {
    int value[VALUES];
    for (u32 i = 0; i < (u32)VALUES; ++i) {
        value[i] = 0;
        if (op1f_param_heard(&op1f_card_blot, ASK, where, i, &value[i]) != 0) value[i] = 0;
    }
    /* The oscillator: three cycles across 30..220, saw minus a shifted saw times wave (blot's own sum). */
    const int wave = value[WAVE] < 0 ? 0 : value[WAVE];
    op1f_paint_text(canvas, 30, 40, wave < 330 ? "wave: saw" : wave > 32437 ? "wave: square" : "wave: saw to square", screen::GREY, 1);
    int px = 0, py = 0;
    for (int x = 0; x <= 189; ++x) {
        const int ph = (x * 1387) & 65535;                     /* 3 cycles over 190 px: 65536 x 3 / 190 */
        const int saw1 = 32767 - ph, saw2 = 32767 - ((ph + 32768) & 65535);
        const int y0 = saw1 - ((saw2 * wave) >> 15);           /* about +-32767 x (1 + wave) */
        const int y = 95 - ((y0 * 30) >> 16);
        if (x) op1f_paint_line(canvas, 30 + px, py, 30 + x, y, 2, screen::BLUE);
        px = x;
        py = y;
    }
    /* The filter envelope: e^(-t / decay) over 400 ms across 260..450. */
    op1f_paint_text(canvas, 260, 40, "filter envelope", screen::GREY, 1);
    const int tau = decay_ms(value[DECAY]);
    const u32 step = port_udiv(35232153u, (u32)(tau > 0 ? tau : 1));   /* per px (2.1 ms): 2^24 x 2.1 / tau, Q24 */
    int env = 1 << 24;
    py = 60;
    for (int x = 1; x <= 190; ++x) {
        env -= ((env >> 12) * (int)(step >> 4)) >> 8;      /* as blot steps its own envelope: no 64-bit product */
        const int y = 130 - ((env >> 9) * 70 >> 15);
        op1f_paint_line(canvas, 260 + x - 1, py, 260 + x, y, 2, screen::RED);
        py = y;
    }
    const int lv = env_seen;
    if (lv > 0) op1f_paint_box(canvas, 446, 130 - ((lv * 70) >> 15) - 3, 6, 6, screen::WHITE);
    screen::header(canvas, "blot", shift != 0, (how & (u32)OP1F_SHOWN_OFF) != 0);
    const u32 first = shift ? 4u : 0u;
    for (u32 k = 0; k < 4u; ++k) {
        const u32 i = first + k;
        if (i >= (u32)VALUES) continue;
        screen::Text t;
        int fraction = 0;
        value_text(i, value[i], t, fraction);
        screen::slot(canvas, k, NAMES[i], fraction, t.s);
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
    if (now->page == &op1f_card_blot && now->canvas != 0 && (how & (u32)OP1F_SHOWN_UP)) paint(now->canvas, now->shift, where, how);
}
