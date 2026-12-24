// What the three effects' PC tests share: a drum and bass loop to hear them on, running an effect's process a block
// at a time as the base would, a stereo WAV writer, and filming a page.
#pragma once
#include "host.h"

enum { FX_RATE = 44100 };
static const unsigned FX_PERIOD_120 = 60211200u;          // a 96th of a beat at 120 bpm, in frames times 2^18
static unsigned fx_period(double bpm) { return (unsigned)(FX_RATE * 60.0 / bpm / 96.0 * 262144.0 + 0.5); }

struct Stereo { std::vector<int> left, right; };          // Q31

static void fx_write_wav(const std::string& path, const Stereo& s) {
    FILE* f = fopen(path.c_str(), "wb");
    if (!f) return;
    unsigned data = (unsigned)s.left.size() * 4, riff = 36 + data, fmt = 16, rate = FX_RATE, byte_rate = FX_RATE * 4;
    unsigned short pcm = 1, channels = 2, align = 4, bits = 16;
    fwrite("RIFF", 1, 4, f); fwrite(&riff, 4, 1, f); fwrite("WAVEfmt ", 1, 8, f); fwrite(&fmt, 4, 1, f);
    fwrite(&pcm, 2, 1, f); fwrite(&channels, 2, 1, f); fwrite(&rate, 4, 1, f); fwrite(&byte_rate, 4, 1, f);
    fwrite(&align, 2, 1, f); fwrite(&bits, 2, 1, f); fwrite("data", 1, 4, f); fwrite(&data, 4, 1, f);
    for (size_t i = 0; i < s.left.size(); ++i) { short v[2] = {(short)(s.left[i] >> 16), (short)(s.right[i] >> 16)}; fwrite(v, 2, 2, f); }
    fclose(f);
}

// Kick, snare, hats and a square bass line: `bars` bars at `bpm`, then `tail` seconds of silence.
static Stereo fx_loop(double bpm, int bars, double tail) {
    const double step = FX_RATE * 60.0 / bpm / 4;
    const int n = (int)(step * 16 * bars), all = ((n + (int)(tail * FX_RATE)) / 64 + 1) * 64;
    std::vector<double> l(all, 0), r(all, 0);
    const int bass[16] = {36, 0, 36, 0, 0, 39, 0, 36, 0, 0, 43, 0, 36, 0, 46, 48};
    unsigned seed = 1;
    for (int s = 0; s < 16 * bars; ++s) {
        const int at = (int)(s * step), k = s % 16;
        for (int i = 0; i < (int)(step * 2) && at + i < n; ++i) {
            const double t = i / (double)FX_RATE;
            if (k % 4 == 0) { const double v = std::sin(2 * M_PI * (48 * t + 30 * (1 - std::exp(-t * 40)) / 40)) * std::exp(-t * 9); l[at + i] += 0.6 * v; r[at + i] += 0.6 * v; }
            if (k == 4 || k == 12) {
                seed = seed * 1664525u + 1013904223u;
                const double v = (((seed >> 8) & 65535) / 32768.0 - 1) * std::exp(-t * 22) + 0.5 * std::sin(2 * M_PI * 190 * t) * std::exp(-t * 30);
                l[at + i] += 0.3 * v; r[at + i] += 0.3 * v;
            }
            if (k % 2 == 1) { seed = seed * 1664525u + 1013904223u; const double v = (((seed >> 8) & 65535) / 32768.0 - 1) * std::exp(-t * 90); l[at + i] += 0.05 * v; r[at + i] += 0.16 * v; }
            if (bass[k] && t < step * 0.9 / FX_RATE) {
                const double f = 440 * std::pow(2.0, (bass[k] - 69) / 12.0), v = (std::fmod(f * t, 1.0) < 0.5 ? 1 : -1) * std::exp(-t * 7);
                l[at + i] += 0.2 * v; r[at + i] += 0.12 * v;
            }
        }
    }
    Stereo out;
    for (int i = 0; i < all; ++i) {
        out.left.push_back((int)(std::fmax(-1, std::fmin(1, l[i])) * 2147483647.0));
        out.right.push_back((int)(std::fmax(-1, std::fmin(1, r[i])) * 2147483647.0));
    }
    return out;
}
static Stereo fx_silence(double seconds) {
    Stereo s;
    s.left.assign(((int)(seconds * FX_RATE) / 64 + 1) * 64, 0);
    s.right = s.left;
    return s;
}

// Runs `process` over the sound a block at a time, in place. on(block) and values(block, v) may change as it goes.
template <typename On, typename Values>
static void fx_run(void (*process)(const Op1fEffectBlock*), void* state, Stereo& s, unsigned period, bool& fresh, On on, Values values, unsigned place = 0) {
    int v[4];
    for (size_t at = 0, b = 0; at + 64 <= s.left.size(); at += 64, ++b) {
        values((unsigned)b, v);
        Op1fEffectBlock blk = {44, place, 64, &s.left[at], &s.right[at], v, on((unsigned)b) ? 1u : 0u, fresh ? 1u : 0u, period, 1, state};
        fresh = false;
        process(&blk);
    }
}
static double fx_peak(const std::vector<int>& x, size_t from = 0, size_t to = (size_t)-1) {
    double m = 0;
    for (size_t i = from; i < to && i < x.size(); ++i) m = std::fmax(m, std::fabs(x[i] / 2147483648.0));
    return m;
}
static size_t fx_first(const std::vector<int>& x, int over = 0) {
    for (size_t i = 0; i < x.size(); ++i) if (std::abs(x[i] >> 16) > over) return i;
    return x.size();
}

// Films a page: `pictures` frames 40 ms apart from `start_ms`, each to <base>_NNN.page (preview.py draws them).
static void fx_film(void (*frame)(const Op1fFrame*), const Op1fCard* card, const std::string& base, int pictures, unsigned start_ms, void (*between)(int) = 0) {
    for (int k = 0; k < pictures; ++k) {
        char name[16];
        snprintf(name, sizeof name, "_%03d.page", k);
        if (between) between(k);
        host_paint_file = fopen((base + name).c_str(), "w");
        Op1fFrame fr = {40, (unsigned)k, start_ms + (unsigned)k * 40u, 0, 0, 0, 0, card, 0, (void*)1};
        frame(&fr);
        fclose(host_paint_file);
        host_paint_file = 0;
    }
}
