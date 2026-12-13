// Stand-ins for the base's helpers, so an engine compiles and runs on a PC (32-bit, OP1F_HOST) for the tests.
// Painting is recorded as a list of shapes that tools/preview.py turns into a picture of the page.
#pragma once
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cmath>
#include <vector>
#include <string>

static FILE* host_paint_file = 0;
static int host_values[8][8];

extern "C" void op1f_paint_box(void*, int x, int y, int w, int h, unsigned colour) {
    if (host_paint_file) fprintf(host_paint_file, "box %d %d %d %d %u\n", x, y, w, h, colour);
}
extern "C" void op1f_paint_line(void*, int x0, int y0, int x1, int y1, int width, unsigned colour) {
    if (host_paint_file) fprintf(host_paint_file, "line %d %d %d %d %d %u\n", x0, y0, x1, y1, width, colour);
}
extern "C" int op1f_paint_text(void*, int x, int y, const char* text, unsigned colour, int scale) {
    if (host_paint_file) fprintf(host_paint_file, "text %d %d %d %u %s\n", x, y, scale, colour, text);
    int n = (int)strlen(text);
    return n ? (6 * n - 1) * scale : 0;
}
extern "C" void op1f_paint_block(void*, int, int, int, int, const unsigned short*, int, int) {}
extern "C" void op1f_paint_mask(void*, int, int, int, int, const unsigned char*, int, unsigned) {}
extern "C" int op1f_param_heard(const Op1fCard*, unsigned, unsigned place, unsigned index, int* out) {
    *out = host_values[place & 7][index & 7];
    return 0;
}
extern "C" int op1f_page_stand_in(const Op1fCard*, unsigned, void*) { return 1; }
extern "C" void op1f_log(int, const char*, int, const char* format, ...) { fprintf(stderr, "log: %s\n", format); }

// A mono WAV of 32-bit frames written as 16 bits.
static void host_write_wav(const char* path, const std::vector<int>& frames, int rate) {
    FILE* f = fopen(path, "wb");
    if (!f) return;
    unsigned data = (unsigned)frames.size() * 2, riff = 36 + data, fmt = 16, byte_rate = rate * 2;
    unsigned short pcm = 1, channels = 1, align = 2, bits = 16;
    fwrite("RIFF", 1, 4, f); fwrite(&riff, 4, 1, f); fwrite("WAVEfmt ", 1, 8, f); fwrite(&fmt, 4, 1, f);
    fwrite(&pcm, 2, 1, f); fwrite(&channels, 2, 1, f); fwrite(&rate, 4, 1, f); fwrite(&byte_rate, 4, 1, f);
    fwrite(&align, 2, 1, f); fwrite(&bits, 2, 1, f); fwrite("data", 1, 4, f); fwrite(&data, 4, 1, f);
    for (int v : frames) { short s = (short)(v >> 16); fwrite(&s, 2, 1, f); }
    fclose(f);
}

// The step the unit hands for a MIDI note: 2^32 x f / 88200.
static unsigned host_step(int note) {
    double f = 440.0 * std::pow(2.0, (note - 69) / 12.0);
    return (unsigned)(f * 4294967296.0 / 88200.0);
}

struct HostStats { double peak = 0, rms = 0, dc = 0; };
static HostStats host_stats(const std::vector<int>& frames) {
    HostStats s;
    double sum = 0, sq = 0;
    for (int v : frames) { double x = v / 2147483648.0; sum += x; sq += x * x; if (std::fabs(x) > s.peak) s.peak = std::fabs(x); }
    s.dc = sum / frames.size();
    s.rms = std::sqrt(sq / frames.size());
    return s;
}

static int host_failures = 0;
#define HOST_CHECK(cond, ...) do { if (!(cond)) { ++host_failures; printf("FAIL: " __VA_ARGS__); printf("\n"); } else { printf("ok: " __VA_ARGS__); printf("\n"); } } while (0)
