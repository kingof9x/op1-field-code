// sync delay on a PC, as the base would run it: checks its timing, mix, tails and limits, renders it over a loop
// (WAV) and films its page (lists of shapes that common/host/preview.py draws).
#include "build_r6e_card.h"
#include "host/fxtest.h"
#include "../syncdelay.cpp"

extern "C" const Op1fCard op1f_card_syncdelay = Op1fCard();
static unsigned char memory[STATE_BYTES] __attribute__((aligned(4)));
static Stereo film_sound;

int main(int argc, char** argv) {
    const std::string dir = argc > 1 ? argv[1] : ".";
    const auto always = [](unsigned) { return true; };
    printf("head: %u bytes, a line: %d frames (%.2f s)\n", (unsigned)sizeof(fxc_delay), (int)LINE, LINE / 44100.0);
    {   // a click, all wet: back on the left after an eighth (11025 frames at 120), on the right after two
        Stereo s = fx_silence(3);
        s.left[0] = s.right[0] = 0x40000000;
        bool fresh = true;
        fx_run(syncdelay_process, memory, s, FX_PERIOD_120, fresh, always, [](unsigned, int* v) { v[0] = 5; v[1] = 50; v[2] = 100; v[3] = 100; });
        HOST_CHECK(fx_first(s.left) == 11025 && fx_first(s.right) == 22050, "a click comes back left after an eighth, right after two (%u, %u)", (unsigned)fx_first(s.left), (unsigned)fx_first(s.right));
        HOST_CHECK(std::abs((s.left[11025] >> 16) - 16384) < 3 && std::abs((s.right[22050] >> 16) - 8192) < 3, "each repeat softer by the feedback (%d, %d)", s.left[11025] >> 16, s.right[22050] >> 16);
    }
    {   // every time at 120 bpm
        const int frames[FXC_LENGTHS] = {2756, 3675, 5512, 7350, 8268, 11025, 14700, 16537, 22050, 33075, 44100};
        bool all = true;
        for (int k = 0; k < FXC_LENGTHS; ++k) {
            Stereo s = fx_silence(1.2);
            s.left[0] = s.right[0] = 0x40000000;
            bool fresh = true;
            static int which;
            which = k;
            fx_run(syncdelay_process, memory, s, FX_PERIOD_120, fresh, always, [](unsigned, int* v) { v[0] = which; v[1] = 0; v[2] = 0; v[3] = 100; });
            if (std::abs((int)fx_first(s.left) - frames[k]) > 1) { all = false; printf("  %s: %u, not %d\n", fxc_length_name[k], (unsigned)fx_first(s.left), frames[k]); }
        }
        HOST_CHECK(all, "all eleven note lengths land where they should at 120 bpm");
    }
    {   // mix 0: bit for bit
        Stereo s = fx_loop(120, 1, 0), dry = s;
        bool fresh = true;
        fx_run(syncdelay_process, memory, s, FX_PERIOD_120, fresh, always, [](unsigned, int* v) { v[0] = 5; v[1] = 95; v[2] = 100; v[3] = 0; });
        HOST_CHECK(s.left == dry.left && s.right == dry.right, "at mix 0 the sound goes out bit for bit as it came");
    }
    {   // switched off: the dry sound whole, the repeats ring out, then nothing is done
        Stereo s = fx_loop(120, 1, 12), dry = s;
        bool fresh = true;
        fx_run(syncdelay_process, memory, s, FX_PERIOD_120, fresh, [](unsigned b) { return b < 689; }, [](unsigned, int* v) { v[0] = 5; v[1] = 60; v[2] = 100; v[3] = 50; });
        const size_t off = 689 * 64;
        bool rang = false;
        for (size_t i = off + 100; i < off + 44100; ++i) if (s.left[i] != dry.left[i]) rang = true;
        HOST_CHECK(rang, "switched off, the repeats ring out over the dry sound");
        HOST_CHECK(fxc_delay_silent((fxc_delay*)memory) && fx_peak(s.left, s.left.size() - 44100) == 0, "and reach silence");
    }
    {   // full scale in, everything at its most: in range
        Stereo s = fx_silence(4);
        for (size_t i = 0; i < s.left.size(); ++i) s.left[i] = s.right[i] = (i / 50) % 2 ? 0x7fffffff : (int)0x80000000u;
        bool fresh = true;
        fx_run(syncdelay_process, memory, s, fx_period(240), fresh, always, [](unsigned, int* v) { v[0] = 0; v[1] = 95; v[2] = 100; v[3] = 50; });
        HOST_CHECK(fx_peak(s.left) <= 1.0, "full scale in at the most feedback stays in range");
    }
    {   // the slowest tempo: a half note that does not fit is halved, not cut
        Stereo s = fx_silence(4);
        s.left[0] = s.right[0] = 0x40000000;
        bool fresh = true;
        fx_run(syncdelay_process, memory, s, fx_period(30), fresh, always, [](unsigned, int* v) { v[0] = 10; v[1] = 0; v[2] = 0; v[3] = 100; });
        HOST_CHECK(fx_first(s.left) == 88200, "a half note at 30 bpm (4 s) is halved to fit: 2 s (%u frames)", (unsigned)fx_first(s.left));
    }
    {   // the render
        Stereo s = fx_loop(120, 4, 4);
        bool fresh = true;
        fx_run(syncdelay_process, memory, s, FX_PERIOD_120, fresh, always, [](unsigned, int* v) { v[0] = 7; v[1] = 45; v[2] = 100; v[3] = 30; });
        fx_write_wav(dir + "/syncdelay_loop.wav", s);
    }
    {   // the page: its defaults with a beat playing, then every knob at each end
        host_values[0][0] = 7; host_values[0][1] = 45; host_values[0][2] = 100; host_values[0][3] = 30;
        syncdelay_shown(0, OP1F_SHOWN_UP);
        film_sound = fx_loop(120, 2, 0);
        static bool fresh = true;
        fx_film(syncdelay_frame, &op1f_card_syncdelay, dir + "/syncdelay_film", 100, 1000, [](int k) {
            Stereo part;
            const size_t from = (size_t)k * 1764 / 64 * 64, to = (size_t)(k + 1) * 1764 / 64 * 64;
            part.left.assign(film_sound.left.begin() + from, film_sound.left.begin() + to);
            part.right.assign(film_sound.right.begin() + from, film_sound.right.begin() + to);
            fx_run(syncdelay_process, memory, part, FX_PERIOD_120, fresh, [](unsigned) { return true; }, [](unsigned, int* v) { for (int i = 0; i < 4; ++i) v[i] = host_values[0][i]; });
        });
        const int ends[3][4] = {{0, 95, 0, 100}, {10, 95, 100, 100}, {0, 0, 0, 0}};
        for (int e = 0; e < 3; ++e) {
            for (int i = 0; i < 4; ++i) host_values[0][i] = ends[e][i];
            Op1fFrame fr = {40, 1, 0, 0, 0, 0, 0, &op1f_card_syncdelay, 0, (void*)1};
            host_check_page(syncdelay_frame, fr, 200, 300, e == 0 ? "sync delay, short and many" : e == 1 ? "sync delay, long" : "sync delay, all at 0");
        }
        syncdelay_shown(0, OP1F_SHOWN_UP | OP1F_SHOWN_OFF);
        host_paint_file = fopen((dir + "/syncdelay_off.page").c_str(), "w");
        Op1fFrame fr = {40, 1, 5000, 0, 0, 0, 0, &op1f_card_syncdelay, 0, (void*)1};
        syncdelay_frame(&fr);
        fclose(host_paint_file);
        host_paint_file = 0;
    }
    printf(host_failures ? "%d check(s) failed\n" : "all checks passed\n", host_failures);
    return host_failures ? 1 : 0;
}
