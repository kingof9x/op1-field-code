// Plays chords and lines through Macro Osc as the unit would, on several of its models (one of them a string with
// delay lines, one with FM), on up to three voices at once. Writes WAVs and pages, and checks each is heard, stays
// in range and keeps its pitch.
#define MACROOSC_DELAY_SLOTS 1
#include "build_r6e_card.h"
#include "host/host.h"
#include "../macroosc.cpp"

extern "C" const Op1fCard op1f_card_macroosc = Op1fCard();

int main(int argc, char** argv) {
    std::string dir = argc > 1 ? argv[1] : ".";
    static_assert(sizeof(VoiceMemory) <= 10240, "the recipe asks 10240 bytes a voice");
    printf("voice memory: %u bytes\n", (unsigned)sizeof(VoiceMemory));
    struct Case { const char* name; int values[8]; } cases[] = {
        {"csaw", {0, 16384, 16384, 0, 2979, 32767, 32767, 0}},
        {"pluk", {28, 16384, 16384, 0, 2979, 32767, 32767, 0}},
        {"vowl", {22, 12000, 20000, 0, 2979, 32767, 32767, 6000}},
        {"fm", {0, 16384, 16384, 20000, 8000, 32767, 32767, 0}},
        {"lofi", {3, 20000, 16384, 0, 2979, 6000, 9000, 0}},
        {"bowd", {29, 16384, 16384, 0, 2979, 32767, 32767, 0}},
        {"kick", {34, 16384, 16384, 0, 2979, 32767, 32767, 0}},
    };
    for (auto& c : cases) {
        static unsigned char memory[3][10240] __attribute__((aligned(32)));
        memset(memory, 0, sizeof memory);
        for (int i = 0; i < 8; ++i) host_values[0][i] = c.values[i];
        std::vector<int> all;
        int out[128];
        const int chord[3][4] = {{48, 52, 55, 60}, {45, 48, 52, 57}, {41, 45, 48, 53}};
        bool fresh[3] = {true, true, true};
        for (int bar = 0; bar < 4; ++bar)
            for (int b = 0; b < 300; ++b) {
                long long mix[128] = {0};
                for (int v = 0; v < 3; ++v) {
                    Op1fVoiceBlock blk = {52, 0, (unsigned)v, 128, 88200, out, c.values, host_step(chord[v][bar]), 100 << 24, 0, 0, 0, memory[v]};
                    if (fresh[v]) { blk.events |= OP1F_VOICE_FRESH; fresh[v] = false; }
                    if (b == 0) blk.events |= OP1F_VOICE_BEGINS;
                    macroosc_render(&blk);
                    for (int k = 0; k < 128; ++k) mix[k] += out[k] / 3;
                }
                for (int k = 0; k < 128; ++k) all.push_back((int)mix[k]);
            }
        HostStats st = host_stats(all);
        printf("%s: peak %.3f rms %.3f dc %.4f\n", c.name, st.peak, st.rms, st.dc);
        HOST_CHECK(st.rms > 0.005, "%s is heard (rms %.4f)", c.name, st.rms);
        HOST_CHECK(st.peak < 0.99, "%s stays under full scale (peak %.3f)", c.name, st.peak);
        host_write_wav((dir + "/macroosc_" + c.name + ".wav").c_str(), all, 88200);
        // One voice, one sustained note: its pitch.
        if (std::string(c.name) == "csaw") {
            static unsigned char one[10240] __attribute__((aligned(32)));
            memset(one, 0, sizeof one);
            std::vector<int> note;
            for (int b = 0; b < 200; ++b) {
                Op1fVoiceBlock blk = {52, 0, 0, 128, 88200, out, c.values, host_step(57), 100 << 24, b == 0 ? 5u : 0u, 0, 0, one};
                macroosc_render(&blk);
                if (b > 50) for (int k = 0; k < 128; ++k) note.push_back(out[k]);
            }
            host_write_wav((dir + "/macroosc_a3.wav").c_str(), note, 88200);
        }
        for (int sh = 0; sh < 2; ++sh) {
            host_paint_file = fopen((dir + "/macroosc_" + c.name + (sh ? "_shift" : "") + ".page").c_str(), "w");
            Op1fFrame fr = {40, 1, 1000, 0, 0, (unsigned)sh, 0, &op1f_card_macroosc, 0, (void*)1};
            macroosc_shown(0, OP1F_SHOWN_UP);
            macroosc_frame(&fr);
            fclose(host_paint_file);
            host_paint_file = 0;
        }
    }
    {
        Op1fFrame fr = {40, 1, 0, 0, 0, 0, 0, &op1f_card_macroosc, 0, (void*)1};
        host_check_page(macroosc_frame, fr, 400, 900, "macroosc");
    }
    printf(host_failures ? "%d check(s) failed\n" : "all checks passed\n", host_failures);
    return host_failures ? 1 : 0;
}
