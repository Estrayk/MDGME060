/* End-to-end check: random X68000 VGM files rendered through
 * x68_engine with core "jarek" and core "claude060" must give the same
 * 16-bit stereo stream and the same activity meters.
 * Usage: x68c_engine_compare [cases] [first_seed] [vgm-or-vgz files...]
 * SPDX-License-Identifier: MIT */
#include "x68_engine.h"
#include <vector>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

static uint32_t st = 1;
static uint32_t rnd() { uint32_t x = st; x ^= x << 13; x ^= x >> 17; x ^= x << 5; return st = x; }
static uint32_t rn(uint32_t n) { return rnd() % n; }

typedef std::vector<unsigned char> Bytes;
static void put32(Bytes& b, unsigned p, unsigned v) { for (int i = 0; i < 4; i++) b[p + i] = (unsigned char)(v >> (8 * i)); }
static void add32(Bytes& b, unsigned v) { for (int i = 0; i < 4; i++) b.push_back((unsigned char)(v >> (8 * i))); }
static void ym(Bytes& b, unsigned r, unsigned v) { b.push_back(0x54); b.push_back((unsigned char)r); b.push_back((unsigned char)v); }
static void oki(Bytes& b, unsigned r, unsigned v) { b.push_back(0xb7); b.push_back((unsigned char)r); b.push_back((unsigned char)v); }
static void wait(Bytes& b) {
    unsigned k = rn(10);
    if (k < 5) { unsigned n = 1 + rn(k ? 800 : 6000); b.push_back(0x61); b.push_back((unsigned char)n); b.push_back((unsigned char)(n >> 8)); }
    else if (k < 7) b.push_back((unsigned char)(0x70 + rn(16)));
    else if (k < 8) b.push_back(0x62);
    else if (k < 9) b.push_back(0x63);
    else { b.push_back(0x61); b.push_back((unsigned char)rn(4)); b.push_back(0); }
}

static void make_vgm(const char* path, bool pcm)
{
    Bytes b(0x100, 0);
    memcpy(&b[0], "Vgm ", 4);
    put32(b, 0x08, 0x171);
    put32(b, 0x34, 0x100 - 0x34);
    static const unsigned clocks[] = {4000000, 3579545, 4000000};
    put32(b, 0x30, clocks[rn(3)]);
    unsigned blocks = 0;
    std::vector<unsigned> sizes;
    if (pcm) {
        put32(b, 0x90, rn(2) ? 8000000 : 4000000);
        b[0x94] = (unsigned char)(rn(4) | 4 | (rn(2) ? 8 : 0));
        blocks = 1 + rn(3);
        for (unsigned i = 0; i < blocks; i++) {
            unsigned len = 500 + rn(12000);
            sizes.push_back(len);
            b.push_back(0x67); b.push_back(0x66); b.push_back(0x04); add32(b, len);
            for (unsigned j = 0; j < len; j++) b.push_back((unsigned char)rnd());
        }
        unsigned char setup[] = {0x90, 0, 0x17, 0, 1, 0x91, 0, 4, 1, 0};
        b.insert(b.end(), setup, setup + sizeof setup);
        unsigned hz = 3000 + rn(20000);
        b.push_back(0x92); b.push_back(0); add32(b, hz);
    }
    /* patch every channel */
    for (unsigned ch = 0; ch < 8; ch++) {
        ym(b, 0x20 + ch, 0xc0 | (rn(8) << 3) | rn(8));
        ym(b, 0x28 + ch, rn(128)); ym(b, 0x30 + ch, rn(64) << 2);
        ym(b, 0x38 + ch, rn(3) ? 0 : rn(256));
        for (unsigned op = 0; op < 4; op++) {
            unsigned s = ch + op * 8;
            ym(b, 0x40 + s, rn(128)); ym(b, 0x60 + s, rn(4) ? rn(40) : rn(128));
            ym(b, 0x80 + s, (rn(4) << 6) | (12 + rn(20))); ym(b, 0xa0 + s, (rn(8) ? 0 : 0x80) | rn(32));
            ym(b, 0xc0 + s, (rn(4) << 6) | (rn(3) ? 0 : rn(32))); ym(b, 0xe0 + s, rn(256));
        }
    }
    if (rn(2)) { ym(b, 0x18, rn(256)); ym(b, 0x19, rn(128)); ym(b, 0x19, 0x80 | rn(128)); ym(b, 0x1b, rn(4)); }
    if (rn(5) == 0) ym(b, 0x0f, 0x80 | rn(32));
    if (rn(8) == 0) { ym(b, 0x10, rn(256)); ym(b, 0x11, rn(4)); ym(b, 0x14, 0x81 | (rn(2) << 2)); }
    unsigned loop = 0, events = 100 + rn(400);
    for (unsigned ev = 0; ev < events; ev++) {
        if (ev == events / 3 && rn(2)) loop = (unsigned)b.size();
        unsigned k = rn(100);
        if (k < 35) { unsigned ch = rn(8); ym(b, 0x08, ch | (rn(4) ? 0x78 : rn(16) << 3)); if (rn(2)) ym(b, 0x28 + ch, rn(128)); }
        else if (k < 55) ym(b, 0x40 + rn(0xc0), rnd());
        else if (k < 62) ym(b, 0x20 + rn(0x20), rnd());
        else if (k < 65) ym(b, rn(2) ? 0x19 : 0x18, rnd());
        else if (pcm && k < 72) oki(b, 0, rn(3) ? 2 : 1);
        else if (pcm && k < 76) oki(b, 2, rn(4));
        else if (pcm && k < 78) oki(b, 0x0c, rn(4));
        else if (pcm && k < 86) {        /* start a block */
            unsigned id = rn(blocks), flags = (rn(2) ? 1 : 0) | (rn(3) ? 0 : 0x10);
            b.push_back(0x95); b.push_back(0); b.push_back((unsigned char)id); b.push_back(0); b.push_back((unsigned char)flags);
        } else if (pcm && k < 89) {      /* start by offset/count */
            unsigned id = rn(blocks), off = 0;
            for (unsigned i = 0; i < id; i++) off += sizes[i];
            unsigned len = sizes[id], start = off + rn(len / 2), count = 1 + rn(len / 2);
            b.push_back(0x93); b.push_back(0); add32(b, start); b.push_back((unsigned char)(0x01 | (rn(2) ? 0x80 : 0) | (rn(3) ? 0 : 0x10))); add32(b, count);
        } else if (pcm && k < 91) { b.push_back(0x94); b.push_back(0); }
        else if (pcm && k < 92) { unsigned hz = 3000 + rn(20000); b.push_back(0x92); b.push_back(0); add32(b, hz); }
        else ym(b, 0x60 + rn(0x20), rn(128));
        if (rn(3)) wait(b);
    }
    wait(b);
    b.push_back(0x66);
    put32(b, 0x04, (unsigned)b.size() - 4);
    if (loop) put32(b, 0x1c, loop - 0x1c);
    FILE* f = fopen(path, "wb");
    if (!f || fwrite(&b[0], 1, b.size(), f) != b.size()) { fprintf(stderr, "cannot write %s\n", path); exit(2); }
    fclose(f);
}

static unsigned long long frames_checked, pcm_frames;
static unsigned songs_with_error;

static int compare(const char* path, unsigned rate, bool loop, unsigned limit, unsigned seed)
{
    const char *ea = 0, *eb = 0;
    X68Engine* a = x68_engine_open(path, rate, "jarek", 0, &ea);
    X68Engine* b = x68_engine_open(path, rate, "claude060", 0, &eb);
    if (!a || !b) {
        if (!a && !b && ea && eb && !strcmp(ea, eb)) return 0;   /* both reject the same way */
        fprintf(stderr, "%s: open mismatch jarek=%s claude060=%s\n", path, ea ? ea : "ok", eb ? eb : "ok");
        return 1;
    }
    x68_engine_loop(a, loop); x68_engine_loop(b, loop);
    std::vector<short> oa(8192 * 2), ob(8192 * 2);
    unsigned total = 0;
    while (total < limit) {
        unsigned n = 1 + rn(rn(4) ? 1024 : 8192);
        unsigned ga = x68_engine_render(a, &oa[0], n), gb = x68_engine_render(b, &ob[0], n);
        if (ga != gb) { fprintf(stderr, "%s seed %u: frame count %u vs %u\n", path, seed, ga, gb); return 1; }
        if (memcmp(&oa[0], &ob[0], ga * 4)) {
            for (unsigned i = 0; i < ga * 2; i++) if (oa[i] != ob[i]) {
                fprintf(stderr, "%s seed %u rate %u: sample %u differs (%d vs %d)\n", path, seed, rate, total + i / 2, oa[i], ob[i]);
                break;
            }
            return 1;
        }
        unsigned fa, pa, fb, pb;
        x68_engine_activity(a, &fa, &pa); x68_engine_activity(b, &fb, &pb);
        if (fa != fb || pa != pb) { fprintf(stderr, "%s: activity differs\n", path); return 1; }
        const char* xa = x68_engine_error(a); const char* xb = x68_engine_error(b);
        if ((xa == 0) != (xb == 0) || (xa && strcmp(xa, xb))) { fprintf(stderr, "%s: error state differs\n", path); return 1; }
        if (pa) pcm_frames += ga;
        total += ga; frames_checked += ga;
        if (ga < n) { if (xa) songs_with_error++; break; }
        if (rn(200) == 0) { x68_engine_restart(a); x68_engine_restart(b); }
    }
    x68_engine_close(a); x68_engine_close(b);
    return 0;
}

int main(int argc, char** argv)
{
    unsigned cases = argc > 1 ? (unsigned)atoi(argv[1]) : 200;
    unsigned first = argc > 2 ? (unsigned)atoi(argv[2]) : 1;
    static const unsigned rates[] = {22050, 44100, 48000, 8000, 11025, 32000};
    int bad = 0;
    for (int i = 3; i < argc; i++)          /* real songs, if supplied */
        for (unsigned r = 0; r < 3; r++) bad |= compare(argv[i], rates[r], true, 44100 * 120, 0);
    for (unsigned seed = first; seed < first + cases; seed++) {
        st = seed * 2654435761u + 99;
        make_vgm("x68c_case.vgm", rn(4) != 0);
        unsigned rate = rn(4) ? rates[rn(6)] : 8000 + rn(40001);
        bad |= compare("x68c_case.vgm", rate, rn(2) != 0, 44100 * 30, seed);
        if (bad) { fprintf(stderr, "FAILED at seed %u (file kept: x68c_case.vgm)\n", seed); return 1; }
    }
    remove("x68c_case.vgm");
    printf("OK: %u generated songs, %llu stereo frames identical (%llu with MSM6258 output; %u songs stopped by a VGM error, identically)\n", cases, frames_checked, pcm_frames, songs_with_error);
    return 0;
}
