/* Playback-cost probe for the X68000 cores.
 *   x68c_bench make song.vgm            write a synthetic song (8 FM voices + MSM6258 hits)
 *   x68c_bench makeheavy song.vgm       same with LFO AM+PM on every voice and noise on channel 7
 *   x68c_bench makedense song.vgm       same as make, with register updates every 4 ms
 *   x68c_bench <core> song.vgm rate N   render N frames with core "jarek" or "claude060"
 * Used on a PC with an m68k instruction tracer to compare executed 68060
 * instructions; the real 68060 remains the reference for speed.
 * SPDX-License-Identifier: MIT */
#include "x68_engine.h"
#include <vector>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef std::vector<unsigned char> Bytes;
static void put32(Bytes& b, unsigned p, unsigned v) { for (int i = 0; i < 4; i++) b[p + i] = (unsigned char)(v >> (8 * i)); }
static void add32(Bytes& b, unsigned v) { for (int i = 0; i < 4; i++) b.push_back((unsigned char)(v >> (8 * i))); }
static void ym(Bytes& b, unsigned r, unsigned v) { b.push_back(0x54); b.push_back((unsigned char)r); b.push_back((unsigned char)v); }
static void wait(Bytes& b, unsigned n) { while (n) { unsigned k = n > 65535 ? 65535 : n; b.push_back(0x61); b.push_back((unsigned char)k); b.push_back((unsigned char)(k >> 8)); n -= k; } }

static int make(const char* path, bool heavy, bool dense = false)
{
    Bytes b(0x100, 0);
    memcpy(&b[0], "Vgm ", 4);
    put32(b, 0x08, 0x171); put32(b, 0x34, 0x100 - 0x34);
    put32(b, 0x30, 4000000); put32(b, 0x90, 8000000); b[0x94] = 4 | 8;   /* 15625 Hz, 4-bit, 12-bit out */
    /* two drum samples */
    unsigned seed = 7;
    for (unsigned k = 0; k < 2; k++) {
        unsigned len = 3000 + k * 2000;
        b.push_back(0x67); b.push_back(0x66); b.push_back(0x04); add32(b, len);
        for (unsigned j = 0; j < len; j++) { seed = seed * 1103515245u + 12345u; b.push_back((unsigned char)(seed >> 16)); }
    }
    unsigned char setup[] = {0x90, 0, 0x17, 0, 1, 0x91, 0, 4, 1, 0};
    b.insert(b.end(), setup, setup + sizeof setup);
    b.push_back(0x92); b.push_back(0); add32(b, 15625);
    /* patches: typical algorithms 4, 7, 2, 5, 0, 4, 3, 6 */
    static const unsigned algs[8] = {4, 7, 2, 5, 0, 4, 3, 6};
    for (unsigned ch = 0; ch < 8; ch++) {
        ym(b, 0x20 + ch, 0xc0 | (((ch * 3) & 7) << 3) | algs[ch]);
        ym(b, 0x38 + ch, heavy ? 0x33 : ch == 2 ? 0x20 : 0);   /* vibrato (heavy: PM+AM on all) */
        for (unsigned op = 0; op < 4; op++) {
            unsigned s = ch + op * 8;
            ym(b, 0x40 + s, 0x01 + op);
            ym(b, 0x60 + s, op == 3 ? 0x08 : 0x20 + ch * 2);
            ym(b, 0x80 + s, 0x1f); ym(b, 0xa0 + s, 0x08 + op); ym(b, 0xc0 + s, 0x04);
            ym(b, 0xe0 + s, 0x27);
        }
    }
    ym(b, 0x18, 0xc0); ym(b, 0x19, 0x80 | 0x20); ym(b, 0x1b, 0);
    if (heavy) { ym(b, 0x19, 0x30); ym(b, 0x1b, 2); ym(b, 0x0f, 0x80 | 0x10); }   /* AM depth, triangle, noise on ch 7 */
    /* 16 bars of 16 steps at 1/8 s; every voice plays */
    static const unsigned notes[16] = {0x4a, 0x4e, 0x51, 0x54, 0x4a, 0x5a, 0x58, 0x54, 0x4e, 0x51, 0x4a, 0x48, 0x45, 0x48, 0x4a, 0x4e};
    for (unsigned step = 0; step < 256; step++) {
        for (unsigned ch = 0; ch < 8; ch++) {
            if ((step + ch) % (1 + ch % 4)) continue;
            ym(b, 0x08, ch);                                      /* key off */
            ym(b, 0x28 + ch, notes[(step + ch * 5) & 15] - (ch & 1) * 0x10);
            ym(b, 0x30 + ch, (step * 4 + ch * 12) & 0xfc);
            ym(b, 0x08, 0x78 | ch);                               /* key on */
        }
        if (step % 4 == 0) { b.push_back(0x95); b.push_back(0); b.push_back((unsigned char)((step / 4) & 1)); b.push_back(0); b.push_back(0); }
        if (step % 4 == 0) { b.push_back(0xb7); b.push_back(2); b.push_back(0); }
        if (dense) {
            /* driver-like: a register update every 4 ms (volume/pitch slides) */
            for (unsigned t = 0; t < 31; t++) {
                unsigned ch = t & 7;
                ym(b, 0x60 + ch + 24, 0x08 + (t & 7));
                ym(b, 0x30 + ch, (t * 8 + step * 4) & 0xfc);
                wait(b, 176);
            }
            wait(b, 44100 / 8 - 31 * 176);
        } else
            wait(b, 44100 / 8);
    }
    b.push_back(0x66);
    put32(b, 0x04, (unsigned)b.size() - 4);
    FILE* f = fopen(path, "wb");
    if (!f || fwrite(&b[0], 1, b.size(), f) != b.size()) return 1;
    fclose(f);
    return 0;
}

int main(int argc, char** argv)
{
    if (argc == 3 && !strcmp(argv[1], "make")) return make(argv[2], false);
    if (argc == 3 && !strcmp(argv[1], "makeheavy")) return make(argv[2], true);
    if (argc == 3 && !strcmp(argv[1], "makedense")) return make(argv[2], false, true);
    if (argc != 5) { fprintf(stderr, "usage: x68c_bench make song.vgm | x68c_bench core song.vgm rate frames\n"); return 20; }
    const char* err = 0;
    X68Engine* e = x68_engine_open(argv[2], (unsigned)atoi(argv[3]), argv[1], 0, &err);
    if (!e) { fprintf(stderr, "%s\n", err); return 10; }
    x68_engine_loop(e, 1);
    unsigned frames = (unsigned)atoi(argv[4]), done = 0, sum = 0;
    static short out[512 * 2];
    while (done < frames) {
        unsigned n = frames - done > 512 ? 512 : frames - done;
        unsigned got = x68_engine_render(e, out, n);
        if (!got) break;
        for (unsigned i = 0; i < got * 2; i++) sum = sum * 31 + (unsigned short)out[i];
        done += got;
    }
    printf("%s frames=%u checksum=%08x\n", argv[1], done, sum);
    x68_engine_close(e);
    return 0;
}
