// spew on a PC, as the base would run it: checks its timing, mix, tails and limits, renders it over a loop
// (WAV) and films its page (lists of shapes that common/host/preview.py draws).
#include "build_r6e_card.h"
#include "host/fxtest.h"
#include "../spew.cpp"

extern "C" const Op1fCard op1f_card_spew = Op1fCard();
static unsigned char memory[STATE_BYTES] __attribute__((aligned(4)));
static Stereo film_sound;

int main(int argc, char** argv) {
    const std::string dir = argc > 1 ? argv[1] : ".";
    const auto always = [](unsigned) { return true; };
    printf("head: %u bytes, a line: %d frames (%.2f s)\n", (unsigned)sizeof(fxc_spew), (int)LINE, LINE / 44100.0);
    {   // mix 0: bit for bit
        Stereo s = fx_loop(120, 1, 0), dry = s;
        bool fresh = true;
        fx_run(spew_process, memory, s, FX_PERIOD_120, fresh, always, [](unsigned, int* v) { v[0] = 100; v[1] = 100; v[2] = 1; v[3] = 0; });
        HOST_CHECK(s.left == dry.left && s.right == dry.right, "at mix 0 the sound goes out bit for bit as it came");
    }
    {   // everything at its most, full scale in: no runaway; then switched off: the dry sound whole again and silence
        Stereo s = fx_silence(8);
        for (size_t i = 0; i < s.left.size(); ++i) s.left[i] = s.right[i] = (i / 45) % 2 ? 0x7fffffff : (int)0x80000000u;
        bool fresh = true;
        fx_run(spew_process, memory, s, FX_PERIOD_120, fresh, always, [](unsigned, int* v) { v[0] = 100; v[1] = 100; v[2] = 1; v[3] = 100; });
        HOST_CHECK(fx_peak(s.left) <= 1.0 && fx_peak(s.right) <= 1.0, "full scale in at the most chaos and feedback stays in range");
        const unsigned steps = ((fxc_spew*)memory)->steps;
        HOST_CHECK(steps >= 63 && steps <= 66, "8 s at 120 bpm at 1/16 is 64 steps (%u)", steps);
        Stereo tail = fx_loop(120, 2, 2), dry = tail;
        fx_run(spew_process, memory, tail, FX_PERIOD_120, fresh, [](unsigned) { return false; }, [](unsigned, int* v) { v[0] = 100; v[1] = 100; v[2] = 1; v[3] = 100; });
        bool rang = false, whole = true;
        for (size_t i = 0; i < 20000; ++i) if (tail.left[i] != dry.left[i]) rang = true;
        for (size_t i = 4 * 44100; i < tail.left.size(); ++i) if (tail.left[i] != dry.left[i] || tail.right[i] != dry.right[i]) whole = false;
        HOST_CHECK(rang, "switched off, what is in the loop rings out");
        HOST_CHECK(whole && fxc_spew_silent((fxc_spew*)memory), "and within 4 s the sound goes out as it came: nothing stuck, nothing leaking in");
    }
    {   // the three rates
        const int want[3] = {32, 64, 128};
        bool all = true;
        for (int k = 0; k < 3; ++k) {
            Stereo s = fx_silence(8);
            bool fresh = true;
            static int which;
            which = k;
            fx_run(spew_process, memory, s, FX_PERIOD_120, fresh, always, [](unsigned, int* v) { v[0] = 50; v[1] = 50; v[2] = which; v[3] = 100; });
            const int steps = (int)((fxc_spew*)memory)->steps;
            if (std::abs(steps - want[k]) > 2) { all = false; printf("  rate %d: %d steps, not %d\n", k, steps, want[k]); }
        }
        HOST_CHECK(all, "the step is an eighth, a sixteenth or a thirty-second of the tempo");
    }
    {   // the renders: played as a punch-in, on for bars 2 and 4
        const int set[3][2] = {{15, 50}, {50, 55}, {100, 100}};
        const char* name[3] = {"spew_low_chaos", "spew_loop", "spew_most"};
        for (int k = 0; k < 3; ++k) {
            Stereo s = fx_loop(120, 4, 4);
            bool fresh = true;
            static int which[2];
            which[0] = set[k][0]; which[1] = set[k][1];
            fx_run(spew_process, memory, s, FX_PERIOD_120, fresh, [](unsigned b) { return (b >= 1378 && b < 2756) || (b >= 4134 && b < 5512); },
                   [](unsigned, int* v) { v[0] = which[0]; v[1] = which[1]; v[2] = 1; v[3] = 100; });
            fx_write_wav(dir + "/" + name[k] + ".wav", s);
        }
    }
    {   // the page: its defaults with a beat playing, then the knobs at their ends, then switched off
        const int start[4] = {50, 55, 1, 100};
        for (int i = 0; i < 4; ++i) host_values[0][i] = start[i];
        spew_shown(0, OP1F_SHOWN_UP);
        film_sound = fx_loop(120, 2, 0);
        static bool fresh = true;
        fx_film(spew_frame, &op1f_card_spew, dir + "/spew_film", 100, 1000, [](int k) {
            Stereo part;
            const size_t from = (size_t)k * 1764 / 64 * 64, to = (size_t)(k + 1) * 1764 / 64 * 64;
            part.left.assign(film_sound.left.begin() + from, film_sound.left.begin() + to);
            part.right.assign(film_sound.right.begin() + from, film_sound.right.begin() + to);
            fx_run(spew_process, memory, part, FX_PERIOD_120, fresh, [](unsigned) { return true; }, [](unsigned, int* v) { for (int i = 0; i < 4; ++i) v[i] = host_values[0][i]; });
        });
        const int ends[3][4] = {{0, 0, 0, 0}, {100, 100, 2, 100}, {100, 0, 0, 50}};
        for (int e = 0; e < 3; ++e) {
            for (int i = 0; i < 4; ++i) host_values[0][i] = ends[e][i];
            Op1fFrame fr = {40, 1, 0, 0, 0, 0, 0, &op1f_card_spew, 0, (void*)1};
            host_check_page(spew_frame, fr, 200, 400, e == 0 ? "spew, knobs low" : e == 1 ? "spew, knobs high" : "spew, mixed");
        }
        spew_shown(0, OP1F_SHOWN_UP | OP1F_SHOWN_OFF);
        host_paint_file = fopen((dir + "/spew_off.page").c_str(), "w");
        Op1fFrame fr = {40, 1, 5000, 0, 0, 0, 0, &op1f_card_spew, 0, (void*)1};
        spew_frame(&fr);
        fclose(host_paint_file);
        host_paint_file = 0;
    }
    printf(host_failures ? "%d check(s) failed\n" : "all checks passed\n", host_failures);
    return host_failures ? 1 : 0;
}
