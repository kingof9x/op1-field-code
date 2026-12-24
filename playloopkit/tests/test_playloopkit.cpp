// Plays every key of playloop kit through the engine as the unit would (stereo voices of 128 frames at 88,200 Hz),
// checks the sounds, writes a tour of the kit and a demo beat to WAV, and records the T1 page for a picture.
//   g++ -m32 -O2 -DOP1F_HOST -I<open-field>/module -Icommon playloopkit/tests/test_playloopkit.cpp -o test && ./test out/
#include "build_r6e_card.h"
#include "host/host.h"

// The base's more values, held here per drum place: what op1f_more_get answers and op1f_more_set changes.
static int host_more[8][48];
static int host_more_sets = 0;
extern "C" int op1f_more_get(const Op1fCard*, unsigned, unsigned place, unsigned index, int* out) {
    if (place < 8 || place >= 16 || index >= 48) return -1;
    *out = host_more[place - 8][index];
    return 0;
}
extern "C" int op1f_more_set(const Op1fCard*, unsigned, unsigned place, unsigned index, int value) {
    if (place < 8 || place >= 16 || index >= 48) return -1;
    host_more[place - 8][index] = value < 0 ? 0 : value > 100 ? 100 : value;
    ++host_more_sets;
    return 0;
}

#include "../playloopkit.cpp"

extern "C" const Op1fCard op1f_card_playloopkit = Op1fCard();

static const int MID[8] = {0, 0x40000000, 0x40000000, 0, 0, 0x40000000, 0x40000000, 0x40000000};

struct Hit { std::vector<int> left, right; int blocks; bool ended; };

// One key, alone on voice 0 of drum sound 0, until it ends (or `most` blocks).
static Hit play(int key, int velocity, const int* values, int crush, unsigned step = 1u << 27, int most = 88200 * 9 / 128, int decay = 50) {
    static Voice memory;
    memset(&memory, 0, sizeof memory);
    int more[48] = {0};
    for (int i = 0; i < 24; ++i) more[DECAY0 + i] = 50;
    more[key] = crush;
    more[DECAY0 + key] = decay;
    int out[256];
    Hit h; h.blocks = 0; h.ended = false;
    for (int b = 0; b < most; ++b) {
        Op1fDrumVoiceBlockMore blk = {{64, 0, 0, 128, 88200, out, values, step, velocity, 0, 0, 0, &memory, (unsigned)key}, more, 48};
        if (b == 0) blk.block.events = OP1F_VOICE_FRESH | OP1F_VOICE_BEGINS;
        unsigned alive = playloopkit_render(&blk.block);
        for (int k = 0; k < 128; ++k) { h.left.push_back(out[2 * k]); h.right.push_back(out[2 * k + 1]); }
        ++h.blocks;
        if (!alive) { h.ended = true; break; }
    }
    return h;
}

static double rms_of(const std::vector<int>& v, size_t from, size_t to) {
    double sq = 0; size_t n = 0;
    for (size_t i = from; i < to && i < v.size(); ++i, ++n) { double x = v[i] / 2147483648.0; sq += x * x; }
    return n ? std::sqrt(sq / n) : 0;
}

static int crossings(const std::vector<int>& v, size_t from, size_t to) {
    int c = 0;
    for (size_t i = from + 1; i < to && i < v.size(); ++i) if ((v[i - 1] < 0) != (v[i] < 0)) ++c;
    return c;
}

// The engine's own voices for a beat: eight voices, a note takes the next, mixed to mono.
struct Mixer {
    Voice voice[8];
    int next = 0;
    int more[48] = {0};
    std::vector<int> mix;
    int pending_key[8], pending_vel[8];
    Mixer() { memset(voice, 0, sizeof voice); for (int i = 0; i < 8; ++i) pending_key[i] = -1; for (int i = 0; i < 24; ++i) more[DECAY0 + i] = 50; }
    void strike(int key, int velocity) { pending_key[next] = key; pending_vel[next] = velocity; next = (next + 1) & 7; }
    void block() {
        int sum[128] = {0}, out[256];
        for (int i = 0; i < 8; ++i) {
            int key = pending_key[i] >= 0 ? pending_key[i] : (int)voice[i].drum;
            Op1fDrumVoiceBlockMore blk = {{64, 0, (unsigned)i, 128, 88200, out, MID, 1u << 27, pending_key[i] >= 0 ? pending_vel[i] : 0,
                                           0, 0, 1, &voice[i], (unsigned)key}, more, 48};
            if (pending_key[i] >= 0) { blk.block.events = OP1F_VOICE_BEGINS; pending_key[i] = -1; }
            playloopkit_render(&blk.block);
            for (int k = 0; k < 128; ++k) sum[k] += (out[2 * k] >> 2) + (out[2 * k + 1] >> 2);
        }
        for (int k = 0; k < 128; ++k) {
            long long s = (long long)sum[k] * 3;   // eight voices at a quarter each, a little louder for listening
            if (s > 2147483647LL) s = 2147483647LL;
            if (s < -2147483647LL) s = -2147483647LL;
            mix.push_back((int)s);
        }
    }
};

int main(int argc, char** argv) {
    std::string dir = argc > 1 ? argv[1] : ".";
    printf("voice memory: %u bytes\n", (unsigned)sizeof(Voice));
    const int HARD = 127 << 24, SOFT = 40 << 24;

    // Every key: heard, under full scale, no DC, ends on its own; softer is quieter.
    for (int key = 0; key < KEYS; ++key) {
        Hit h = play(key, HARD, MID, 0);
        HostStats st = host_stats(h.left);
        double ms = h.left.size() * 1000.0 / 88200.0;
        double loud = rms_of(h.left, 0, 88200 / 10);
        printf("key %2d %-12s peak %.3f rms(100 ms) %.3f length %.0f ms\n", key + 1, KIT[key].name, st.peak, loud, ms);
        HOST_CHECK(loud > 0.01, "key %d (%s) is heard", key + 1, KIT[key].name);
        HOST_CHECK(st.peak < 0.99, "key %d (%s) stays under full scale (peak %.3f)", key + 1, KIT[key].name, st.peak);
        HOST_CHECK(std::fabs(st.dc) < 0.02, "key %d (%s) has no DC offset (%.4f)", key + 1, KIT[key].name, st.dc);
        HOST_CHECK(h.ended, "key %d (%s) ends on its own (%.0f ms)", key + 1, KIT[key].name, ms);
        Hit s = play(key, SOFT, MID, 0);
        double soft = rms_of(s.left, 0, 88200 / 10);
        HOST_CHECK(soft < loud, "key %d (%s): a soft hit is quieter (%.3f < %.3f)", key + 1, KIT[key].name, soft, loud);
    }

    // Tune: the kick an octave up (the unit hands the key's pitch as the step) crosses zero more often.
    {
        int up[8]; memcpy(up, MID, sizeof up); up[0] = 12 << 25;
        Hit a = play(0, HARD, MID, 0), b = play(0, HARD, up, 0, 1u << 28);
        int ca = crossings(a.left, 8820, 17640), cb = crossings(b.left, 8820, 17640);
        HOST_CHECK(cb > ca * 3 / 2, "tune: the kick an octave up is higher (%d against %d crossings)", cb, ca);
    }
    // Decay, the key's own value: up makes the long kick ring longer; down, shorter.
    {
        const int most = 88200 * 9 / 128;
        Hit a = play(1, HARD, MID, 0), b = play(1, HARD, MID, 0, 1u << 27, most, 100), c = play(1, HARD, MID, 0, 1u << 27, most, 0);
        HOST_CHECK(b.blocks > a.blocks && c.blocks < a.blocks, "decay: %d < %d < %d blocks", c.blocks, a.blocks, b.blocks);
    }
    // A real kit: every key's start and end at its own slice of the sample and the fade at 0. The sound stays as designed.
    {
        bool same = true;
        for (int key = 0; key < KEYS; ++key) {
            int sliced[8] = {0, (int)(0x7fffffffu / 24u * (unsigned)key), (int)(0x7fffffffu / 24u * (unsigned)(key + 1)), 0, 0, 0x40000000, 0, 0x40000000};
            Hit a = play(key, HARD, MID, 0), b = play(key, HARD, sliced, 0);
            if (a.left != b.left) { same = false; printf("key %d differs on a sliced kit\n", key + 1); }
        }
        HOST_CHECK(same, "a sliced kit's start, end and fade 0 play every key as designed");
        int more_snap[8]; memcpy(more_snap, MID, sizeof more_snap); more_snap[6] = 0x7f000000;
        Hit a = play(6, HARD, MID, 0), b = play(6, HARD, more_snap, 0);
        HOST_CHECK(rms_of(b.left, 0, 8820) > rms_of(a.left, 0, 8820), "fade above its middle adds snap to the snare");
    }
    // Pan: all the way left leaves the right side silent.
    {
        int left[8]; memcpy(left, MID, sizeof left); left[5] = 0;
        Hit h = play(6, HARD, left, 0);
        HOST_CHECK(rms_of(h.right, 0, h.right.size()) < 1e-6 && rms_of(h.left, 0, h.left.size()) > 0.01, "pan: hard left is silent on the right");
    }
    // Crush: changes the sound, more crush changes it more, and 0 is exactly the clean sound.
    {
        Hit clean = play(6, HARD, MID, 0), zero = play(6, HARD, MID, 0), some = play(6, HARD, MID, 40), most = play(6, HARD, MID, 100);
        double d_some = 0, d_most = 0; bool same = clean.left == zero.left;
        size_t n = clean.left.size();
        for (size_t i = 0; i < n && i < some.left.size() && i < most.left.size(); ++i) {
            double c = clean.left[i] / 2147483648.0;
            d_some += (some.left[i] / 2147483648.0 - c) * (some.left[i] / 2147483648.0 - c);
            d_most += (most.left[i] / 2147483648.0 - c) * (most.left[i] / 2147483648.0 - c);
        }
        HOST_CHECK(same, "crush 0 leaves the snare as it is");
        HOST_CHECK(d_most > d_some && d_some > 0, "crush: 100 changes the snare more than 40 (%.4f > %.4f)", d_most, d_some);
        int distinct = 0;
        { std::vector<int> seen; for (size_t i = 0; i < 4410 && i < most.left.size(); ++i) { int x = most.left[i]; bool found = false; for (int y : seen) if (y == x) { found = true; break; } if (!found) { seen.push_back(x); if (seen.size() > 200) break; } } distinct = (int)seen.size(); }
        HOST_CHECK(distinct < 64, "crush 100 leaves few levels in the first 50 ms (%d)", distinct);
    }
    // Hat choke: a closed hat on the same drum sound cuts the open hat within a few blocks.
    {
        static Voice open_v, closed_v;
        memset(&open_v, 0, sizeof open_v); memset(&closed_v, 0, sizeof closed_v);
        int more[48] = {0}, out[256];
        for (int i = 0; i < 24; ++i) more[DECAY0 + i] = 50;
        int blocks_after = -1;
        for (int b = 0; b < 2000; ++b) {
            Op1fDrumVoiceBlockMore o = {{64, 0, 1, 128, 88200, out, MID, 1u << 27, HARD, b == 0 ? (unsigned)(OP1F_VOICE_FRESH | OP1F_VOICE_BEGINS) : 0u, 0, 0, &open_v, 13}, more, 48};
            unsigned alive = playloopkit_render(&o.block);
            if (b == 20) {
                Op1fDrumVoiceBlockMore c = {{64, 0, 0, 128, 88200, out, MID, 1u << 27, HARD, OP1F_VOICE_FRESH | OP1F_VOICE_BEGINS, 0, 0, &closed_v, 12}, more, 48};
                playloopkit_render(&c.block);
            }
            if (!alive) { blocks_after = b - 20; break; }
        }
        HOST_CHECK(blocks_after > 0 && blocks_after < 20, "hat choke: the open hat ends %d blocks after the closed hat", blocks_after);
    }

    // The page: nothing struck, a snare struck, and with shift after turning crush up three steps.
    memset(host_more, 0, sizeof host_more);
    for (int i = 0; i < 24; ++i) host_more[0][DECAY0 + i] = 50;
    playloopkit_shown(OP1F_PLACE_DRUM, OP1F_SHOWN_UP);
    Op1fFrame fr = {40, 1, 1000, 1, 0, 0, 0, &op1f_card_playloopkit, 0, (void*)1};
    g_page_key[0] = 0;
    host_paint_file = fopen((dir + "/playloopkit_idle.page").c_str(), "w");
    playloopkit_frame(&fr);
    fclose(host_paint_file);
    play(8, HARD, MID, 0);                                   // strikes "rim" on drum sound 0
    host_paint_file = fopen((dir + "/playloopkit_page.page").c_str(), "w");
    playloopkit_frame(&fr);
    fclose(host_paint_file);
    for (int i = 0; i < 3; ++i) {
        Op1fInput turn = {40, OP1F_TURN, 0, 1024, 1, 0, 1, 1, 0, OP1F_KEY_THREAD};
        HOST_CHECK(playloopkit_input(&turn) != 0, "shift and the blue knob on the page are taken");
    }
    Op1fInput plain = {40, OP1F_TURN, 0, 1024, 1, 0, 0, 1, 0, OP1F_KEY_THREAD};
    HOST_CHECK(playloopkit_input(&plain) == 0, "the blue knob without shift goes on to the drum sampler");
    fr.shift = 1;
    host_paint_file = fopen((dir + "/playloopkit_page_shift.page").c_str(), "w");
    playloopkit_frame(&fr);
    fclose(host_paint_file);
    host_paint_file = 0;
    HOST_CHECK(host_more[0][CRUSH0 + 8] == 6, "three turns with shift set the rim's crush to 6 (%d)", host_more[0][CRUSH0 + 8]);

    // A tour of the kit (each key in turn) and a demo beat, for listening.
    {
        Mixer m;
        for (int key = 0; key < KEYS; ++key) {
            m.strike(key, HARD);
            for (int b = 0; b < 240; ++b) m.block();          // about 0.35 s each
        }
        host_write_wav((dir + "/playloopkit_tour.wav").c_str(), m.mix, 88200);
    }
    {
        Mixer m;
        // Two bars at 120 bpm, sixteenths of 172 blocks... a sixteenth is 0.125 s = 86 blocks.
        const char* kick  = "x...x...x..x.x..";
        const char* snare = "....x.......x...";
        const char* hat   = "x.x.x.x.x.x.x.xo";
        const char* perc  = "...c......c..w..";
        for (int bar = 0; bar < 4; ++bar)
            for (int st = 0; st < 16; ++st) {
                if (kick[st] == 'x') m.strike(bar & 1 ? 4 : 0, HARD);
                if (snare[st] == 'x') m.strike(bar == 3 && st == 12 ? 7 : 6, HARD);
                if (hat[st] == 'x') m.strike(12, st & 2 ? SOFT : HARD);
                if (hat[st] == 'o') m.strike(13, HARD);
                if (perc[st] == 'c') m.strike(18, SOFT);
                if (perc[st] == 'w') m.strike(23, HARD);
                for (int b = 0; b < 86; ++b) m.block();
            }
        HostStats st = host_stats(m.mix);
        HOST_CHECK(st.peak < 1.0 && st.rms > 0.01, "the demo beat plays (peak %.3f, rms %.3f)", st.peak, st.rms);
        host_write_wav((dir + "/playloopkit_beat.wav").c_str(), m.mix, 88200);
    }

    printf("%d check(s) failed\n", host_failures);
    return host_failures ? 1 : 0;
}
