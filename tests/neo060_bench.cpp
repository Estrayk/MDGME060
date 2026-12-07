/* Playback-cost probe for the Neo Geo cores.
 *   neo060_bench make song.vgm | makeheavy song.vgm | maketimers song.vgm
 *   neo060_bench <core> song.vgm rate frames       core: "mame" or "claude060"
 * Used with an m68k instruction tracer on a PC; the real 68060 decides.
 * SPDX-License-Identifier: MIT */
#include "neo_engine.h"
#include "neo060_song.h"
#include <stdlib.h>

int main(int argc, char** argv)
{
    if (argc == 3 && !strcmp(argv[1], "make")) return neo060song::save(argv[2], neo060song::bench_song(false)) ? 0 : 1;
    if (argc == 3 && !strcmp(argv[1], "makeheavy")) return neo060song::save(argv[2], neo060song::bench_song(true)) ? 0 : 1;
    if (argc == 3 && !strcmp(argv[1], "maketimers")) return neo060song::save(argv[2], neo060song::bench_song(false, true)) ? 0 : 1;
    if (argc != 5) { fprintf(stderr, "usage: neo060_bench make|makeheavy|maketimers song.vgm | neo060_bench core song.vgm rate frames\n"); return 20; }
    const char* err = 0;
    NeoEngine* e = neo_engine_open(argv[2], (unsigned)atoi(argv[3]), argv[1], 0, &err);
    if (!e) { fprintf(stderr, "%s\n", err); return 10; }
    neo_engine_loop(e, 1);
    unsigned frames = (unsigned)atoi(argv[4]), done = 0, sum = 0;
    static short out[512 * 2];
    while (done < frames) {
        unsigned n = frames - done > 512 ? 512 : frames - done;
        unsigned got = neo_engine_render(e, out, n);
        if (!got) break;
        for (unsigned i = 0; i < got * 2; i++) sum = sum * 31 + (unsigned short)out[i];
        done += got;
    }
    printf("%s frames=%u checksum=%08x\n", argv[1], done, sum);
    neo_engine_close(e);
    return 0;
}
