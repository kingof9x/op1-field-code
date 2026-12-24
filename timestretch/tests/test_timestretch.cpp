// SPDX-License-Identifier: AGPL-3.0-only
// Plays a made-up clip through the engine as the unit would: a 2 s tone of 220 Hz that pulses on each beat of
// 120 bpm. Checks repitch (pitch and length move together), timestretch (the tempo moves, the pitch stays), once and
// loop, reverse, a stereo clip, the drop key, and paints the page.
#include "build_r6e_card.h"
#include "host/host.h"

// The base's sample helpers, standing in: a drop puts host_clip into the slot.
static std::vector<short> host_clip;
static unsigned host_clip_stereo, host_ticket, host_dropped[8], host_riding = 1u;
extern "C" const unsigned op1f_sample_1 = 1;
extern "C" unsigned op1f_riding(const Op1fCard*, unsigned) { return host_riding; }
extern "C" int op1f_sample_drop(const Op1fCard*, unsigned, unsigned place) {
    host_dropped[place & 7] = (unsigned)host_clip.size() / (host_clip_stereo ? 2u : 1u);
    return (int)++host_ticket;
}
extern "C" int op1f_sample_get(const Op1fCard*, unsigned place, Op1fSample* out) {
    out->bytes = 36;
    out->data = host_clip.data();
    out->stereo = host_clip_stereo;
    out->room = host_clip_stereo ? 264600 : 529200;
    out->capacity = out->room;
    out->dropped = host_dropped[place & 7];
    out->ticket = 0;
    out->done = host_ticket;
    out->answer = (int)host_dropped[place & 7];
    return 0;
}

#include "../timestretch.cpp"

extern "C" const Op1fCard op1f_card_timestretch = Op1fCard();

static const double PI = 3.14159265358979;

static void make_clip(bool stereo) {
    host_clip.clear();
    host_clip_stereo = stereo;
    for (int n = 0; n < 88200; ++n) {
        const double t = n / 44100.0, beat = std::fmod(t, 0.5);
        const double env = 0.25 + 0.75 * std::exp(-beat * 12.0);
        const short x = (short)(14000 * env * std::sin(2 * PI * 220 * t));
        host_clip.push_back(x);
        if (stereo) host_clip.push_back(x);
    }
}

// The period the unit hands at a tempo: a 96th of a beat in frames at 44.1 kHz, times 2^18.
static unsigned period_of(double bpm) { return (unsigned)(44100.0 * 60.0 / bpm / 96.0 * 262144.0); }

// The strongest frequency between 100 and 1000 Hz, by a plain DFT over a stretch of the sound.
static double peak_hz(const std::vector<int>& s, size_t from, size_t n) {
    double best = 0, at = 0;
    for (double f = 100; f < 1000; f += 1) {
        double re = 0, im = 0;
        for (size_t k = 0; k < n; ++k) {
            const double x = s[from + k] / 2147483648.0, w = 2 * PI * f * k / 88200.0;
            re += x * std::cos(w);
            im += x * std::sin(w);
        }
        const double m = re * re + im * im;
        if (m > best) best = m, at = f;
    }
    return at;
}

// How long the sound lasts (the last frame above a small level), in seconds.
static double length_s(const std::vector<int>& s) {
    size_t last = 0;
    for (size_t k = 0; k < s.size(); ++k)
        if (std::abs(s[k] / 2147483648.0) > 0.01) last = k;
    return last / 88200.0;
}

// The time between the clip's beats, from the loudness of 10 ms windows: the mean gap between rises.
static double beat_s(const std::vector<int>& s) {
    const size_t w = 882;
    std::vector<double> loud;
    for (size_t k = 0; k + w <= s.size(); k += w) {
        double m = 0;
        for (size_t j = 0; j < w; ++j) m = std::max(m, std::fabs(s[k + j] / 2147483648.0));
        loud.push_back(m);
    }
    double most = 0;
    for (double m : loud) most = std::max(most, m);
    std::vector<size_t> rises;
    for (size_t i = 1; i < loud.size(); ++i)
        if (loud[i] > 0.35 * most && loud[i] > loud[i - 1] * 1.4 && (rises.empty() || i - rises.back() > 10)) rises.push_back(i);
    if (rises.size() < 3) return 0;
    return (double)(rises.back() - rises.front()) / (rises.size() - 1) * 0.01;
}

struct Run {
    int values[8];
    int note = 60;
    double seconds = 5;
    double bpm = 120;
    unsigned place = 0;
};

static std::vector<int> play(const Run& r) {
    static unsigned char memory[128] __attribute__((aligned(4)));
    memset(memory, 0, sizeof memory);
    std::vector<int> all;
    int out[128];
    int values[8];
    memcpy(values, r.values, sizeof values);
    const int blocks = (int)(r.seconds * 88200 / 128);
    for (int b = 0; b < blocks; ++b) {
        Op1fVoiceBlock blk = {52, r.place, 0, 128, 88200, out, values, host_step(r.note), 100 << 24, 0, period_of(r.bpm), 0, memory};
        if (b == 0) blk.events = OP1F_VOICE_FRESH | OP1F_VOICE_BEGINS;
        timestretch_render(&blk);
        for (int k = 0; k < 128; ++k) all.push_back(out[k]);
    }
    return all;
}

// The drop, as a person makes it: the page up, the drop key down and up, then a frame.
static void drop(unsigned place) {
    timestretch_shown(place, OP1F_SHOWN_UP);
    Op1fInput down = {40, OP1F_DOWN, 11, 0, 0, 0, 0, 1, 0, OP1F_KEY_THREAD};
    Op1fInput up = {40, OP1F_UP, 11, 0, 0, 0, 0, 1, 0, OP1F_KEY_THREAD};
    HOST_CHECK(timestretch_input(&down) == 1, "the drop key's down is taken on the page");
    HOST_CHECK(quiet[place] == 1, "the voices fade while the drop is under way");
    HOST_CHECK(timestretch_input(&up) == 1, "the drop key's up asks for the drop");
    Op1fFrame fr = {40, 1, 100, 0, 0, 0, 0, &op1f_card_timestretch, 0, 0};
    timestretch_frame(&fr);
    HOST_CHECK(quiet[place] == 0 && drop_ticket == 0, "the drop's answer comes back in a frame");
}

int main(int argc, char** argv) {
    std::string dir = argc > 1 ? argv[1] : ".";
    static_assert(sizeof(VoiceMemory) <= 128, "the recipe asks 128 bytes a voice");
    printf("voice memory: %u bytes\n", (unsigned)sizeof(VoiceMemory));
    const int base[8] = {0, 32767, 0, 120, 0, 0, 0, 26214};

    // No clip yet: silence.
    {
        Run r;
        memcpy(r.values, base, sizeof r.values);
        r.seconds = 0.5;
        HostStats st = host_stats(play(r));
        HOST_CHECK(st.peak == 0, "no clip: silence");
    }
    // A turn of a knob or another key goes on to the unit.
    {
        Op1fInput turn = {40, OP1F_TURN, 0, 1024, 0, 0, 0, 1, 0, OP1F_KEY_THREAD};
        Op1fInput other = {40, OP1F_DOWN, 7, 0, 0, 0, 0, 1, 0, OP1F_KEY_THREAD};
        HOST_CHECK(timestretch_input(&turn) == 0 && timestretch_input(&other) == 0, "knobs and other keys go on");
    }
    make_clip(false);
    drop(0);
    HOST_CHECK(clips[0].frames == 88200, "the dropped clip is in slot 1 (%u frames)", clips[0].frames);

    struct Case { const char* name; int note; double bpm; int mode, play, reverse, pitch; double hz, length, beat; };
    const Case cases[] = {
        {"repitch_c4", 60, 120, 0, 1, 0, 0, 220, 2.0, 0.5},
        {"repitch_c5", 72, 120, 0, 1, 0, 0, 440, 1.0, 0.25},
        {"repitch_slow", 60, 60, 0, 1, 0, 0, 110, 4.0, 1.0},      // the project at half the clip's tempo: a tape
        {"stretch_slow", 60, 60, 1, 1, 0, 0, 220, 4.0, 1.0},      // the same, timestretched: the pitch stays
        {"stretch_fast", 60, 180, 1, 1, 0, 0, 220, 1.333, 0.333},
        {"stretch_up5", 60, 120, 1, 1, 0, 5, 293.7, 2.0, 0.5},    // the pitch knob, not the length
        {"stretch_e4", 64, 120, 1, 1, 0, 0, 277.2, 2.0, 0.5},     // a key, not the length
        {"reverse", 60, 120, 0, 1, 1, 0, 220, 2.0, 0},
    };
    for (const Case& c : cases) {
        Run r;
        memcpy(r.values, base, sizeof r.values);
        r.values[MODE] = c.mode;
        r.values[PLAY] = c.play;
        r.values[REVERSE] = c.reverse;
        r.values[PITCH] = c.pitch;
        r.note = c.note;
        r.bpm = c.bpm;
        r.seconds = c.length + 1.0;
        std::vector<int> s = play(r);
        HostStats st = host_stats(s);
        const double hz = peak_hz(s, 4410, 8820), len = length_s(s), beat = c.beat > 0 ? beat_s(s) : 0;
        printf("%s: peak %.3f rms %.3f, %.1f Hz, %.2f s long, beat %.3f s\n", c.name, st.peak, st.rms, hz, len, beat);
        HOST_CHECK(std::fabs(hz - c.hz) < c.hz * 0.015, "%s plays at %.0f Hz (%.1f)", c.name, c.hz, hz);
        HOST_CHECK(std::fabs(len - c.length) < 0.06, "%s lasts %.2f s (%.2f)", c.name, c.length, len);
        if (c.beat > 0) HOST_CHECK(std::fabs(beat - c.beat) < c.beat * 0.08, "%s beats every %.3f s (%.3f)", c.name, c.beat, beat);
        HOST_CHECK(st.peak < 0.99 && st.peak > 0.2, "%s stays in range (peak %.3f)", c.name, st.peak);
        host_write_wav((dir + "/timestretch_" + c.name + ".wav").c_str(), s, 88200);
    }
    // Loop: keeps playing past the clip's end; the markers cut a part.
    {
        Run r;
        memcpy(r.values, base, sizeof r.values);
        r.values[START] = 8192;     // 0.5 s
        r.values[END] = 16384;      // 1.0 s
        r.seconds = 3;
        std::vector<int> s = play(r);
        HOST_CHECK(length_s(s) > 2.9, "loop keeps playing (%.2f s)", length_s(s));
        const double beat = beat_s(s);
        HOST_CHECK(std::fabs(beat - 0.5) < 0.04, "a one-beat loop repeats every 0.5 s (%.3f)", beat);
        host_write_wav((dir + "/timestretch_loop.wav").c_str(), s, 88200);
    }
    // A stereo clip, dropped into slot 3.
    {
        host_riding = 1u | 4u;
        make_clip(true);
        drop(2);
        HOST_CHECK(clips[2].frames == 88200 && clips[2].stereo == 1, "a stereo clip in slot 3");
        Run r;
        memcpy(r.values, base, sizeof r.values);
        r.values[PLAY] = 1;
        r.values[MODE] = 1;
        r.bpm = 90;
        r.place = 2;
        r.seconds = 3.6;
        std::vector<int> s = play(r);
        const double hz = peak_hz(s, 4410, 8820), len = length_s(s);
        HOST_CHECK(std::fabs(hz - 220) < 4 && std::fabs(len - 2.667) < 0.06, "the stereo clip stretches to 90 bpm (%.1f Hz, %.2f s)", hz, len);
    }
    // A slot that leaves the engine forgets its clip.
    {
        host_riding = 1u;
        Op1fFrame fr = {40, 1, 200, 0, 0, 0, 0, 0, 0, 0};
        timestretch_frame(&fr);
        HOST_CHECK(clips[2].frames == 0 && clips[0].frames == 88200, "slot 3 off the engine: its clip is let go");
    }
    // The page: no clip, a clip, and with shift.
    for (int k = 0; k < 3; ++k) {
        const char* names[3] = {"empty", "clip", "clip_shift"};
        const unsigned place = k == 0 ? 5u : 0u;
        const int shown[8] = {4915, 27000, 3, 128, 0, 1, 1, 26214};
        for (int i = 0; i < 8; ++i) host_values[place][i] = shown[i];
        timestretch_shown(place, OP1F_SHOWN_UP);
        playhead[0] = 52000;
        heard[0] = heard[0] + 1u;
        Op1fFrame fr = {40, 1, 1000, 0, 0, (unsigned)(k == 2), 0, &op1f_card_timestretch, 0, (void*)1};
        for (int f = 0; f < 9; ++f) {      // the outline is built over a few frames
            host_paint_file = fopen((dir + "/timestretch_" + names[k] + ".page").c_str(), "w");
            timestretch_frame(&fr);
            fclose(host_paint_file);
            host_paint_file = 0;
            fr.ms += 16;
            if (f == 0) heard[0] = heard[0] + 1u;
        }
    }
    // The outline is the sample: every column's lowest and highest frame, for clips long, short and stereo.
    {
        const unsigned lengths[] = {88200, 100, 431, 433, 1000003, 264600};
        for (unsigned n = 0; n < 6; ++n) {
            const bool stereo = n == 5;
            host_clip.clear();
            host_clip_stereo = stereo;
            unsigned seed = 12345u + n;
            for (unsigned f = 0; f < lengths[n] * (stereo ? 2u : 1u); ++f) {
                seed = seed * 1664525u + 1013904223u;
                const double swell = std::sin(f * 9.0 / lengths[n]);
                host_clip.push_back((seed >> 20) == 7u ? (short)-32768 : (short)((int)(short)(seed >> 16) * swell * 0.6));
            }
            drop(0);
            Op1fFrame fr = {40, 1, 3000, 0, 0, 0, 0, &op1f_card_timestretch, 0, (void*)1};
            timestretch_shown(0, OP1F_SHOWN_UP);
            int pictures = 0;
            for (; pictures < 100 && (pictures == 0 || page.built < 432u); ++pictures) timestretch_frame(&fr);
            int wrong = page.built == 432u ? 0 : 1000;
            for (unsigned c = 0; c < 432u; ++c) {
                const unsigned a = (unsigned)((unsigned long long)c * lengths[n] / 432u);
                unsigned b = (unsigned)((unsigned long long)(c + 1u) * lengths[n] / 432u);
                if (b <= a) b = a + 1u;
                double low = 1e9, high = -1e9;
                for (unsigned f = a; f < b; ++f) {
                    const double x = stereo ? std::floor((host_clip[f * 2] + host_clip[f * 2 + 1]) / 2.0) : host_clip[f];
                    if (x < low) low = x;
                    if (x > high) high = x;
                }
                if (std::fabs(page.lowest[c] - low * 40 / 32768) > 0.501 || std::fabs(page.highest[c] - high * 40 / 32768) > 0.501) ++wrong;
            }
            HOST_CHECK(wrong == 0, "the outline of %u frames%s is the sample's, column for column (%d off, %d pictures)", lengths[n],
                       stereo ? " in stereo" : "", wrong, pictures);
        }
    }
    {
        Op1fFrame fr = {40, 1, 0, 0, 0, 0, 0, &op1f_card_timestretch, 0, (void*)1};
        host_check_page(timestretch_frame, fr, 400, 900, "timestretch");
    }
    printf(host_failures ? "%d checks failed\n" : "all checks passed\n", host_failures);
    return host_failures ? 1 : 0;
}
