/* Playback-cost probe for the Mega Drive path.
 *   md_ym060_bench make kind song.vgm          kind 0..3 (see md060_song.h)
 *   md_ym060_bench <core> song.vgm rate frames [fast]     core: gme or asm060
 * SPDX-License-Identifier: MIT */
#include "engine.h"
extern int md_ym060_enabled, md_fir060_enabled;
#include "md060_song.h"
#include <stdlib.h>

int main(int argc, char** argv)
{
    if (argc == 4 && !strcmp(argv[1], "make")) return md060song::save(argv[3], md060song::bench_song(atoi(argv[2]))) ? 0 : 1;
    if (argc < 5) { fprintf(stderr, "usage: md_ym060_bench make kind song.vgm | md_ym060_bench core song.vgm rate frames [fast]\n"); return 20; }
    bool fast = argc > 5 && !strcmp(argv[5], "fast");
    Vgm_Emu emu;
    if (strcmp(argv[1], "gme") && strcmp(argv[1], "asm060")) { fprintf(stderr, "core: gme or asm060\n"); return 20; }
    md_ym060_enabled = md_fir060_enabled = !strcmp(argv[1], "asm060");
    emu.performance_mode(fast, 0);
    emu.ignore_silence(true);
    const char* err = emu.set_sample_rate(atol(argv[3]));
    if (!err) err = load_vgm(emu, argv[2], false);
    if (!err) err = emu.start_track(0);
    if (!err) emu.set_fade(3L * 3600 * 1000); /* 64-bit hosts: GME's "no fade" value is truncated */
    if (err) { fprintf(stderr, "%s\n", err); return 10; }
    unsigned frames = (unsigned)atoi(argv[4]), done = 0, sum = 0;
    static short out[512 * 2];
    while (done < frames) {
        unsigned n = frames - done > 512 ? 512 : frames - done;
        err = emu.play(n * 2, out);
        if (err) { fprintf(stderr, "%s\n", err); return 10; }
        for (unsigned i = 0; i < n * 2; i++) sum = sum * 31 + (unsigned short)out[i];
        done += n;
    }
    printf("%s frames=%u checksum=%08x\n", argv[1], done, sum);
    return 0;
}
