// tape echo on a PC, as the base would run it: checks its timing, mix, tails and limits, renders it over a loop
// (WAV) and films its page (lists of shapes that common/host/preview.py draws).
#include "build_r6e_card.h"
#include "host/fxtest.h"
#include "../tapeecho.cpp"

extern "C" const Op1fCard op1f_card_tapeecho = Op1fCard();
static unsigned char memory[STATE_BYTES] __attribute__((aligned(4)));
static Stereo film_sound;

int main(int argc, char** argv) {
    const std::string dir = argc > 1 ? argv[1] : ".";
    const auto always = [](unsigned) { return true; };
    printf("head: %u bytes, the line: %d frames (%.2f s)\n", (unsigned)sizeof(fxc_echo), (int)LINE, LINE / 44100.0);
    {   // a burst, all wet: back after about an eighth, the same on both sides, each repeat softer
        Stereo s = fx_silence(3);
        for (int i = 0; i < 400; ++i) s.left[i] = s.right[i] = (int)(1.2e9 * std::sin(2 * M_PI * 440 * i / 44100.0));
        bool fresh = true;
        fx_run(tapeecho_process, memory, s, FX_PERIOD_120, fresh, always, [](unsigned, int* v) { v[0] = 5; v[1] = 60; v[2] = 50; v[3] = 100; });
        const size_t first = fx_first(s.left, 40);
        HOST_CHECK(first > 10900 && first < 11150, "a burst comes back after about an eighth (%u of 11025 frames)", (unsigned)first);
        HOST_CHECK(s.left == s.right, "both sides hear the same");
        const double a = fx_peak(s.left, 10900, 11700), b = fx_peak(s.left, 21900, 22800), c = fx_peak(s.left, 32900, 33900);
        HOST_CHECK(a > 0.2 && b < a && c < b && c > 0.02, "the repeats die away (%.3f %.3f %.3f)", a, b, c);
    }
    {   // mix 0: bit for bit
        Stereo s = fx_loop(120, 1, 0), dry = s;
        bool fresh = true;
        fx_run(tapeecho_process, memory, s, FX_PERIOD_120, fresh, always, [](unsigned, int* v) { v[0] = 5; v[1] = 98; v[2] = 50; v[3] = 0; });
        HOST_CHECK(s.left == dry.left && s.right == dry.right, "at mix 0 the sound goes out bit for bit as it came");
    }
    {   // the most feedback, loud: in range; switched off it rings out and reaches silence
        Stereo s = fx_silence(4);
        for (size_t i = 0; i < s.left.size(); ++i) s.left[i] = s.right[i] = (i / 50) % 2 ? 0x7fffffff : (int)0x80000000u;
        bool fresh = true;
        fx_run(tapeecho_process, memory, s, FX_PERIOD_120, fresh, always, [](unsigned, int* v) { v[0] = 2; v[1] = 98; v[2] = 50; v[3] = 50; });
        HOST_CHECK(fx_peak(s.left) <= 1.0, "full scale in at the most feedback stays in range");
        Stereo tail = fx_silence(150);
        fx_run(tapeecho_process, memory, tail, FX_PERIOD_120, fresh, [](unsigned) { return false; }, [](unsigned, int* v) { v[0] = 2; v[1] = 98; v[2] = 50; v[3] = 50; });
        HOST_CHECK(fx_peak(tail.left, 0, 44100) > 0.01, "switched off, the repeats ring out");
        HOST_CHECK(fxc_echo_silent((fxc_echo*)memory) && fx_peak(tail.left, tail.left.size() - 44100) == 0, "and reach silence, even from the most feedback");
    }
    {   // the renders: dark, and thin with a lot of feedback and the time turned half way through
        Stereo s = fx_loop(120, 4, 4);
        bool fresh = true;
        fx_run(tapeecho_process, memory, s, FX_PERIOD_120, fresh, always, [](unsigned, int* v) { v[0] = 7; v[1] = 55; v[2] = 35; v[3] = 35; });
        fx_write_wav(dir + "/tapeecho_loop.wav", s);
        s = fx_loop(120, 4, 4);
        fresh = true;
        fx_run(tapeecho_process, memory, s, FX_PERIOD_120, fresh, always, [](unsigned b, int* v) { v[0] = b < 2756 ? 5 : 8; v[1] = 88; v[2] = 70; v[3] = 40; });
        fx_write_wav(dir + "/tapeecho_thin_time_turned.wav", s);
    }
    {   // the page: its defaults with a beat playing, then the knobs at their ends, then switched off
        const int start[4] = {7, 55, 35, 35};
        for (int i = 0; i < 4; ++i) host_values[0][i] = start[i];
        tapeecho_shown(0, OP1F_SHOWN_UP);
        film_sound = fx_loop(120, 2, 0);
        static bool fresh = true;
        fx_film(tapeecho_frame, &op1f_card_tapeecho, dir + "/tapeecho_film", 100, 1000, [](int k) {
            Stereo part;
            const size_t from = (size_t)k * 1764 / 64 * 64, to = (size_t)(k + 1) * 1764 / 64 * 64;
            part.left.assign(film_sound.left.begin() + from, film_sound.left.begin() + to);
            part.right.assign(film_sound.right.begin() + from, film_sound.right.begin() + to);
            fx_run(tapeecho_process, memory, part, FX_PERIOD_120, fresh, [](unsigned) { return true; }, [](unsigned, int* v) { for (int i = 0; i < 4; ++i) v[i] = host_values[0][i]; });
        });
        const int ends[3][4] = {{0, 0, 0, 0}, {10, 98, 100, 100}, {5, 98, 50, 50}};
        for (int e = 0; e < 3; ++e) {
            for (int i = 0; i < 4; ++i) host_values[0][i] = ends[e][i];
            Op1fFrame fr = {40, 1, 0, 0, 0, 0, 0, &op1f_card_tapeecho, 0, (void*)1};
            host_check_page(tapeecho_frame, fr, 200, 400, e == 0 ? "tape echo, knobs low" : e == 1 ? "tape echo, knobs high" : "tape echo, mixed");
        }
        tapeecho_shown(0, OP1F_SHOWN_UP | OP1F_SHOWN_OFF);
        host_paint_file = fopen((dir + "/tapeecho_off.page").c_str(), "w");
        Op1fFrame fr = {40, 1, 5000, 0, 0, 0, 0, &op1f_card_tapeecho, 0, (void*)1};
        tapeecho_frame(&fr);
        fclose(host_paint_file);
        host_paint_file = 0;
    }
    printf(host_failures ? "%d check(s) failed\n" : "all checks passed\n", host_failures);
    return host_failures ? 1 : 0;
}
