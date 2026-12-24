// Plays a 303 line through blot as the unit would (one voice), for each of its sounds: accented notes at velocity
// 110, the rest at 80. Writes the sound to WAV and the page to a list of shapes, and checks the sound is there and
// stays in range.
#include "build_r6e_card.h"
#include "host/host.h"
#include "../blot.cpp"

extern "C" const Op1fCard op1f_card_blot = Op1fCard();

int main(int argc, char** argv) {
    std::string dir = argc > 1 ? argv[1] : ".";
    static_assert(sizeof(VoiceMemory) <= 64, "the recipe asks 64 bytes a voice");
    printf("voice memory: %u bytes\n", (unsigned)sizeof(VoiceMemory));
    const char* sounds[3] = {"blot", "squelch", "square"};
    const int kn[3][7] = {{9000, 22000, 18000, 9000, 0, 0, 0}, {5000, 30000, 26000, 5000, 0, 26000, 8000}, {7000, 26000, 22000, 12000, 32767, 20000, 16000}};
    const int line[16] = {36, 36, 48, 0, 39, 36, 0, 43, 36, 46, 0, 36, 48, 41, 0, 39};
    const int accent[16] = {1, 0, 0, 0, 1, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 1};
    for (int s = 0; s < 3; ++s) {
        static unsigned char memory[64] __attribute__((aligned(4)));
        memset(memory, 0, sizeof memory);
        int values[7];
        for (int i = 0; i < 7; ++i) host_values[0][i] = values[i] = kn[s][i];
        std::vector<int> all;
        int out[128];
        bool fresh = true;
        for (int bar = 0; bar < 4; ++bar)
            for (int st = 0; st < 16; ++st)
                for (int b = 0; b < 80; ++b) {
                    const int note = line[st];
                    Op1fVoiceBlock blk = {52, 0, 0, 128, 88200, out, values, host_step(note ? note : 36), (accent[st] ? 110 : 80) << 24, 0, 0, 0, memory};
                    if (fresh) { blk.events |= OP1F_VOICE_FRESH; fresh = false; }
                    if (b == 0 && note) blk.events |= OP1F_VOICE_BEGINS;
                    if (b == 40 && note) blk.events |= OP1F_VOICE_ENDS;
                    blot_render(&blk);
                    for (int k = 0; k < 128; ++k) all.push_back(out[k]);
                }
        HostStats st = host_stats(all);
        printf("%s: peak %.3f rms %.3f dc %.4f\n", sounds[s], st.peak, st.rms, st.dc);
        HOST_CHECK(st.rms > 0.02, "%s is heard (rms %.3f)", sounds[s], st.rms);
        HOST_CHECK(st.peak < 0.99, "%s stays under full scale (peak %.3f)", sounds[s], st.peak);
        HOST_CHECK(std::fabs(st.dc) < 0.01, "%s has no DC offset (%.4f)", sounds[s], st.dc);
        host_write_wav((dir + "/blot_" + sounds[s] + ".wav").c_str(), all, 88200);
        for (int sh = 0; sh < 2; ++sh) {
            host_paint_file = fopen((dir + "/blot_" + sounds[s] + (sh ? "_shift" : "") + ".page").c_str(), "w");
            Op1fFrame fr = {40, 1, 1000, 0, 0, (unsigned)sh, 0, &op1f_card_blot, 0, (void*)1};
            blot_shown(0, OP1F_SHOWN_UP);
            blot_frame(&fr);
            fclose(host_paint_file);
            host_paint_file = 0;
        }
    }
    {
        Op1fFrame fr = {40, 1, 0, 0, 0, 0, 0, &op1f_card_blot, 0, (void*)1};
        host_check_page(blot_frame, fr, 400, 900, "blot");
    }
    printf(host_failures ? "%d check(s) failed\n" : "all checks passed\n", host_failures);
    return host_failures ? 1 : 0;
}
