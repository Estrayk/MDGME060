/* Differential test: Neo Geo core "claude060" (src/neo060.c) against
 * core "mame" (src/neo_core.c).
 *   neo060_compare [cases] [first_seed]        chip level, random writes
 *   neo060_compare engine [cases] [first_seed] [files...]   whole engine
 * Every output sample and every activity mask must match exactly.
 * SPDX-License-Identifier: MIT */
#include "neo_core.h"
#include "neo060.h"
#include "neo_engine.h"
#include "neo060_song.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <vector>

static uint32_t st = 1;
static uint32_t rnd() { uint32_t x = st; x ^= x << 13; x ^= x >> 17; x ^= x << 5; return st = x; }
static uint32_t rn(uint32_t n) { return rnd() % n; }
static unsigned long long samples, writes, frames, pcm_frames;

static void fail(const char* what, unsigned seed, unsigned ev, unsigned i, long a, long b)
{
    fprintf(stderr, "MISMATCH %s seed=%u event=%u sample=%u mame=%ld claude060=%ld\n", what, seed, ev, i, a, b);
    exit(1);
}

struct Pair { void* a; Neo060* b; };
static void W(Pair& p, unsigned port, unsigned r, unsigned v)
{
    neo_core_write(p.a, port, r & 0xff, v & 0xff);
    neo060_write(p.b, port, r & 0xff, v & 0xff);
    writes++;
}

static void fm_reg(Pair& p, bool sane)
{
    unsigned port = rn(2), k = rn(100);
    unsigned ch = sane ? 1 + rn(2) : rn(4);
    unsigned slot = rn(4), base, v = rnd() & 0xff;
    static const unsigned bases[] = {0x30, 0x40, 0x50, 0x60, 0x70, 0x80, 0x90, 0xa0, 0xa4, 0xa8, 0xac, 0xb0, 0xb4};
    base = bases[rn(13)];
    if (base == 0x90 && sane && rn(4)) v = 0;                    /* SSG-EG mostly off */
    if (base == 0x40 && sane) v = rn(4) ? rn(48) : rn(128);
    if (k < 3) { W(p, port, rnd(), v); return; }                 /* anything at all */
    if (base >= 0xa0) W(p, port, base + ch, v);
    else W(p, port, base + ch + slot * 4, v);
}

static void random_write(Pair& p, bool sane, bool csm)
{
    unsigned k = rn(100);
    if (k < 20) { unsigned c = rn(8); W(p, 0, 0x28, (rnd() & 0xf0) | c); }          /* key on/off, any channel */
    else if (k < 55) fm_reg(p, sane);
    else if (k < 58) W(p, 0, 0x22, rnd());                                         /* LFO */
    else if (k < 61) {                                                              /* timers, CSM, 3-slot */
        static const unsigned t[] = {0x24, 0x25, 0x26, 0x27};
        unsigned r = t[rn(4)], v = rnd() & 0xff;
        if (r == 0x27 && !csm) v &= 0x3f;
        if (csm && rn(2)) {                     /* fast timer A, CSM on/off */
            static const unsigned m[] = {0x85, 0x05, 0x45, 0x81, 0x00, 0x95};
            W(p, 0, 0x24, 0xf0 | rn(16)); W(p, 0, 0x25, 3);
            r = 0x27; v = m[rn(6)];
        }
        W(p, 0, r, v);
    }
    else if (k < 68) W(p, 0, rn(14), rnd());                                       /* SSG */
    else if (k < 76) {                                                              /* ADPCM-A */
        unsigned c = rn(6), w = rn(6);
        if (w == 0) W(p, 1, 0x00, rn(8) ? (1u << c) : rnd());
        else if (w == 1) W(p, 1, 0x01, rnd());
        else if (w == 2) W(p, 1, 0x08 + c, rnd());
        else if (w == 3) { W(p, 1, 0x10 + c, rn(256)); W(p, 1, 0x18 + c, rn(4)); }
        else { W(p, 1, 0x20 + c, rn(256)); W(p, 1, 0x28 + c, rn(4)); }
    }
    else if (k < 84) {                                                              /* ADPCM-B */
        static const unsigned b[] = {0x10, 0x11, 0x12, 0x13, 0x14, 0x15, 0x19, 0x1a, 0x1b, 0x1c};
        unsigned r = b[rn(10)], v = rnd() & 0xff;
        if (r == 0x10) v = rn(3) ? 0x80 : rn(2) ? 0x01 : rnd() & 0xff;
        if (r == 0x13 || r == 0x15) v = rn(4);
        W(p, 0, r, v);
    }
    else if (k < 86) W(p, 1, rn(0x30), rnd());                                     /* any ADPCM-A register */
    else fm_reg(p, sane);
}

static void patch(Pair& p)
{
    for (unsigned port = 0; port < 2; port++)
        for (unsigned ch = 1; ch < 3; ch++) {
            for (unsigned s = 0; s < 4; s++) {
                unsigned o = ch + s * 4;
                W(p, port, 0x30 + o, rn(128)); W(p, port, 0x40 + o, rn(4) ? rn(40) : rn(128));
                W(p, port, 0x50 + o, (rn(4) << 6) | (12 + rn(20))); W(p, port, 0x60 + o, (rn(6) ? 0 : 0x80) | rn(32));
                W(p, port, 0x70 + o, rn(3) ? 0 : rn(32)); W(p, port, 0x80 + o, rnd());
                W(p, port, 0x90 + o, rn(6) ? 0 : 8 | rn(8));
            }
            W(p, port, 0xb0 + ch, rn(64)); W(p, port, 0xb4 + ch, 0xc0 | (rn(3) ? 0 : rn(64)));
            W(p, port, 0xa4 + ch, rn(64)); W(p, port, 0xa0 + ch, rn(256));
        }
}

static void test_chip(unsigned seed)
{
    static const unsigned rates[] = {22050, 44100, 48000, 11025, 8000, 32000, 55555};
    unsigned rate = rates[rn(7)];
    if (rate == 55555) rate = 8000 + rn(40001);
    unsigned clock = rn(4) ? 8000000 : 4000000 + rn(8000000);
    if (seed % 13 == 0) { clock = 8000000; rate = 8000000 / 144; }     /* freqbase exactly 1.0 */
    unsigned asz = rn(4) ? 0x100000 + rn(0x100000) : rn(2) ? 0 : 0x1000;
    unsigned bsz = rn(4) ? 0x80000 + rn(0x80000) : rn(2) ? 0 : 0x1000;
    Pair p;
    p.a = neo_core_open(clock, rate, asz, bsz);
    p.b = neo060_open(clock, rate, asz, bsz);
    if (!p.a || !p.b) { fprintf(stderr, "alloc\n"); exit(2); }
    /* gains: default, the three fast mixer paths, and generic */
    unsigned g = rn(6);
    if (g == 1) { neo_core_gain(p.a, 128, 384, 65536 * 2); neo060_gain(p.b, 128, 384, 65536 * 2); }
    else if (g == 2) { neo_core_gain(p.a, 128, 131, 65536 * 2); neo060_gain(p.b, 128, 131, 65536 * 2); }
    else if (g == 3) { unsigned f = rn(400), s = rn(400), gg = 30000 + rn(100000); neo_core_gain(p.a, f, s, gg); neo060_gain(p.b, f, s, gg); }
    std::vector<unsigned char> rom(0x20000);
    for (size_t i = 0; i < rom.size(); i++) rom[i] = (unsigned char)rnd();
    if (asz) { unsigned at = rn(0x80000); neo_core_rom(p.a, 0, at, (unsigned)rom.size(), &rom[0]); neo060_rom(p.b, 0, at, (unsigned)rom.size(), &rom[0]); }
    if (bsz) { unsigned at = rn(0x40000); neo_core_rom(p.a, 1, at, (unsigned)rom.size(), &rom[0]); neo060_rom(p.b, 1, at, (unsigned)rom.size(), &rom[0]); }
    bool sane = rn(3) != 0, csm = rn(5) == 0;
    if (sane) patch(p);
    static int la[256], ra[256], lb[256], rb[256];
    unsigned events = 80 + rn(250);
    for (unsigned ev = 0; ev < events; ev++) {
        unsigned w = sane ? rn(4) : 1 + rn(5);
        if (sane && rn(2)) { unsigned c = 1 + rn(2) + (rn(2) ? 4 : 0); W(p, 0, 0x28, (rn(4) ? 0xf0 : rnd() & 0xf0) | c); }
        while (w--) random_write(p, sane, csm);
        if (rn(400) == 0) { neo_core_reset(p.a); neo060_reset(p.b); }
        unsigned reps = 1 + rn(rn(6) ? 3 : 30);
        while (reps--) {
            unsigned n = rn(4) ? 1 + rn(256) : 1 + rn(4);
            if (csm && rn(3) == 0) n = 1;
            neo_core_render(p.a, n, la, ra);
            neo060_render(p.b, n, lb, rb);
            for (unsigned i = 0; i < n; i++) {
                if (la[i] != lb[i]) fail("left", seed, ev, i, la[i], lb[i]);
                if (ra[i] != rb[i]) fail("right", seed, ev, i, ra[i], rb[i]);
            }
            samples += n;
        }
        unsigned a1, a2, b1, b2;
        neo_core_activity(p.a, &a1, &a2); neo060_activity(p.b, &b1, &b2);
        if (a1 != b1 || a2 != b2) fail("activity", seed, ev, 0, (long)(a1 | a2 << 8), (long)(b1 | b2 << 8));
    }
    neo_core_close(p.a);
    neo060_close(p.b);
}

/* ---- whole engine with VGM files ---- */

static neo060song::Bytes random_song()
{
    using namespace neo060song;
    Bytes b = header();
    if (rn(3) == 0) b[0x7c] = (unsigned char)rnd();                   /* volume modifier */
    Bytes a(0x10000 + rn(0x30000)), bb(0x10000 + rn(0x30000));
    for (size_t i = 0; i < a.size(); i++) a[i] = (unsigned char)rnd();
    for (size_t i = 0; i < bb.size(); i++) bb[i] = (unsigned char)rnd();
    rom(b, 0x82, 0x100000, 0, a);
    rom(b, 0x83, 0x100000, 0, bb);
    for (unsigned c = 0; c < 4; c++) fm_patch(b, c, rn(8), rn(8), rn(3) ? 0 : rn(64));
    w(b, 0, 0x22, rn(2) ? 0x08 | rn(8) : 0);
    w(b, 0, 0x07, rnd() & 0x3f);
    for (unsigned k = 0; k < 3; k++) w(b, 0, 0x08 + k, rn(32));
    w(b, 1, 0x01, rn(64));
    for (unsigned k = 0; k < 6; k++) w(b, 1, 0x08 + k, rnd());
    w(b, 0, 0x11, rnd() & 0xc0); w(b, 0, 0x1b, rnd()); w(b, 0, 0x19, rnd()); w(b, 0, 0x1a, rnd());
    if (rn(4) == 0) { w(b, 0, 0x26, rnd()); w(b, 0, 0x27, 0x0a | (rn(2) ? 0x05 : 0)); }   /* timers as drivers do */
    unsigned loop = 0, events = 100 + rn(300);
    for (unsigned ev = 0; ev < events; ev++) {
        if (ev == events / 3 && rn(2)) loop = (unsigned)b.size();
        unsigned k = rn(100);
        if (k < 30) fm_note(b, rn(4), rn(8), rn(2048));
        else if (k < 45) { unsigned c = rn(4); w(b, fm_port(c), 0x40 + fm_off(c) + rn(4) * 4, rn(80)); }
        else if (k < 55) { unsigned c = rn(6), s = rn(0x200); w(b, 1, 0x10 + c, s & 0xff); w(b, 1, 0x18 + c, s >> 8); w(b, 1, 0x20 + c, (s + 4 + rn(40)) & 0xff); w(b, 1, 0x28 + c, (s + 44) >> 8); w(b, 1, 0x00, 1u << c); }
        else if (k < 60) { unsigned s = rn(0x300); w(b, 0, 0x12, s & 0xff); w(b, 0, 0x13, s >> 8); w(b, 0, 0x14, (s + rn(64)) & 0xff); w(b, 0, 0x15, (s + 64) >> 8); w(b, 0, 0x10, 0x01); w(b, 0, 0x10, 0x80 | (rn(4) ? 0 : 0x10)); }
        else if (k < 70) { unsigned r = rn(14); w(b, 0, r, rnd()); }
        else if (k < 74) w(b, 0, 0x22, rn(2) ? 0x08 | rn(8) : 0);
        else if (k < 78) { unsigned c = rn(4); w(b, fm_port(c), 0xb4 + fm_off(c), rnd()); }
        else if (k < 80) w(b, 1, 0x00, 0x80 | rn(64));
        else if (k < 82) w(b, 0, 0x27, rnd() & 0x3f);
        else { unsigned c = rn(4); w(b, fm_port(c), 0x90 + fm_off(c) + rn(4) * 4, rn(5) ? 0 : 8 | rn(8)); }
        if (rn(3)) wait(b, 1 + rn(rn(5) ? 700 : 6000));
    }
    wait(b, 100);
    finish(b, loop);
    return b;
}

static int engine_compare(const char* path, unsigned rate, bool loop, unsigned limit)
{
    const char *ea = 0, *eb = 0;
    NeoEngine* a = neo_engine_open(path, rate, "mame", 0, &ea);
    NeoEngine* b = neo_engine_open(path, rate, "claude060", 0, &eb);
    if (!a || !b) {
        if (!a && !b && !strcmp(ea, eb)) return 0;
        fprintf(stderr, "%s: open differs (%s / %s)\n", path, ea ? ea : "ok", eb ? eb : "ok");
        return 1;
    }
    neo_engine_loop(a, loop); neo_engine_loop(b, loop);
    std::vector<short> oa(8192 * 2), ob(8192 * 2);
    unsigned total = 0;
    while (total < limit) {
        unsigned n = 1 + rn(rn(4) ? 1024 : 8192);
        unsigned ga = neo_engine_render(a, &oa[0], n), gb = neo_engine_render(b, &ob[0], n);
        if (ga != gb) { fprintf(stderr, "%s: frame count %u vs %u\n", path, ga, gb); return 1; }
        if (memcmp(&oa[0], &ob[0], ga * 4)) {
            for (unsigned i = 0; i < ga * 2; i++) if (oa[i] != ob[i]) { fprintf(stderr, "%s rate %u: frame %u differs (%d vs %d)\n", path, rate, total + i / 2, oa[i], ob[i]); break; }
            return 1;
        }
        unsigned a1, a2, b1, b2;
        neo_engine_activity(a, &a1, &a2); neo_engine_activity(b, &b1, &b2);
        if (a1 != b1 || a2 != b2) { fprintf(stderr, "%s: activity differs\n", path); return 1; }
        if (a2) pcm_frames += ga;
        total += ga; frames += ga;
        if (ga < n) break;
        if (rn(300) == 0) { neo_engine_restart(a); neo_engine_restart(b); }
    }
    neo_engine_close(a); neo_engine_close(b);
    return 0;
}

int main(int argc, char** argv)
{
    if (!neo060_tables_ok()) { fprintf(stderr, "table self-check failed\n"); return 1; }
    if (argc > 1 && !strcmp(argv[1], "engine")) {
        unsigned cases = argc > 2 ? (unsigned)atoi(argv[2]) : 50, first = argc > 3 ? (unsigned)atoi(argv[3]) : 1;
        static const unsigned rates[] = {22050, 44100, 48000, 8000, 11025, 32000};
        for (int i = 4; i < argc; i++)
            for (unsigned r = 0; r < 3; r++) { st = 77 + r; if (engine_compare(argv[i], rates[r], true, 44100 * 60)) return 1; }
        for (unsigned seed = first; seed < first + cases; seed++) {
            st = seed * 2654435761u + 5;
            if (!neo060song::save("neo060_case.vgm", random_song())) return 2;
            unsigned rate = rn(4) ? rates[rn(6)] : 8000 + rn(40001);
            if (engine_compare("neo060_case.vgm", rate, rn(2) != 0, 44100 * 20)) { fprintf(stderr, "FAILED at seed %u (neo060_case.vgm kept)\n", seed); return 1; }
        }
        remove("neo060_case.vgm");
        printf("OK: engine, %u generated songs, %llu stereo frames identical (%llu with ADPCM output)\n", cases, frames, pcm_frames);
        return 0;
    }
    unsigned cases = argc > 1 ? (unsigned)atoi(argv[1]) : 300, first = argc > 2 ? (unsigned)atoi(argv[2]) : 1;
    for (unsigned seed = first; seed < first + cases; seed++) {
        st = seed * 2246822519u + 3;
        test_chip(seed);
    }
    printf("OK: %u cases, %llu samples, %llu YM2610 writes identical\n", cases, samples, writes);
    return 0;
}
