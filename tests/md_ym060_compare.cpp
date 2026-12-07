/* Differential test: the 68060 assembly loops (src/ym2612_060.S, enabled by
 * md_ym060_enabled) against GME's C loops in vendor/gme/Ym2612_Emu.cpp.
 *   md_ym060_compare N seed                       chip level, N random cases
 *   md_ym060_compare engine N seed [files.vgm]    whole Vgm_Emu, random songs + files
 * SPDX-License-Identifier: MIT */
#include "Ym2612_Emu.h"
extern int md_ym060_enabled, md_fir060_enabled;
#include "engine.h"
#include "md060_song.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <vector>

static unsigned rs;
static unsigned rnd() { rs = rs * 1103515245u + 12345u; return (rs >> 16) & 0x7fff; }
static unsigned rn(unsigned n) { return (unsigned)(((unsigned long)rnd() << 15 | rnd()) % n); }
static unsigned long long samples = 0, writes = 0, audible = 0;

static void fail(const char* what, unsigned c, unsigned step)
{
    fprintf(stderr, "FAIL %s case %u step %u\n", what, c, step);
    exit(1);
}

/* One register write, biased towards what music drivers do. */
static void rand_write(Ym2612_Emu& a, Ym2612_Emu& b, unsigned profile)
{
    unsigned port = rn(2), ch = rn(3), sl = rn(4), r = 0, v = rnd() & 255;
    unsigned k = rn(100);
    if (k < 18) { port = 0; r = 0x28; v = (rn(16) << 4) | ch | (rn(2) << 2); if (rn(8) == 0) v = rnd() & 255; }
    else if (k < 30) { r = 0xa4 + ch; v = rnd() & 0x3f; }
    else if (k < 42) { r = 0xa0 + ch; }
    else if (k < 50) { r = 0x40 + ch + sl * 4; v = rnd() & 0x7f; }
    else if (k < 55) { r = 0x50 + ch + sl * 4; }
    else if (k < 60) { r = 0x60 + ch + sl * 4; }
    else if (k < 64) { r = 0x70 + ch + sl * 4; }
    else if (k < 69) { r = 0x80 + ch + sl * 4; }
    else if (k < 73) { r = 0x30 + ch + sl * 4; }
    else if (k < 77) { r = 0x90 + ch + sl * 4; if (profile & 1) v = 8 + rn(8); else if (rn(3)) v = 0; }
    else if (k < 81) { r = 0xb0 + ch; }
    else if (k < 85) { r = 0xb4 + ch; }
    else if (k < 88) { port = 0; r = 0x22; if (!(profile & 2) && rn(2)) v &= 7; }
    else if (k < 91) { port = 0; r = 0x27; if (!(profile & 4)) v &= 0x3f; }
    else if (k < 93) { port = 0; r = 0x24 + rn(3); }
    else if (k < 95) { port = 0; r = 0x2b; }
    else if (k < 97) { port = 0; r = 0xa8 + rn(3) + 4 * rn(2); }
    else { r = 0x20 + rn(0xe0); }
    if (rn(64) == 0) r = rnd() & 255;
    if (port) { a.write1(r, v); b.write1(r, v); } else { a.write0(r, v); b.write0(r, v); }
    writes++;
}

static int chip_case(unsigned c)
{
    static const double rates[] = { 11025, 22050, 33075, 44100, 48000, 53267, 66150, 72000, 8000, 32000 };
    static const double clocks[] = { 7670454, 7600489, 7670453, 8000000, 6000000 };
    double rate = rn(4) ? rates[rn(10)] : 8000 + rn(80000);
    double clock = clocks[rn(5)];
    unsigned profile = rn(8);
    Ym2612_Emu a, b;
    if (a.set_rate(rate, clock) || b.set_rate(rate, clock)) return 2;
    if (rn(4) == 0) { unsigned m = rn(64); a.mute_voices(m); b.mute_voices(m); }
    std::vector<short> pa(8192), pb(8192);
    unsigned steps = 40 + rn(200);
    for (unsigned s = 0; s < steps; s++) {
        unsigned nw = rn(4) == 0 ? rn(40) : rn(6);
        for (unsigned i = 0; i < nw; i++) rand_write(a, b, profile);
        if (rn(200) == 0) { a.reset(); b.reset(); }
        if (rn(50) == 0) { unsigned m = rn(64); a.mute_voices(m); b.mute_voices(m); }
        unsigned n = rn(5) == 0 ? 1 + rn(4) : rn(3) == 0 ? 1 + rn(4000) : 1 + rn(600);
        for (unsigned i = 0; i < n * 2; i++) pa[i] = pb[i] = (short)rnd();
        md_ym060_enabled = md_fir060_enabled = 0; a.run((int)n, &pa[0]);
        md_ym060_enabled = md_fir060_enabled = 1; b.run((int)n, &pb[0]);
        if (memcmp(&pa[0], &pb[0], n * 4)) {
            for (unsigned i = 0; i < n * 2; i++) if (pa[i] != pb[i]) { fprintf(stderr, "sample %u: %d %d (rate %g clock %g)\n", i / 2, pa[i], pb[i], rate, clock); break; }
            fail("samples", c, s);
        }
        if (a.activity_mask() != b.activity_mask()) fail("activity", c, s);
        samples += n;
    }
    return 0;
}

/* Random Mega Drive VGM: FM, PSG, legacy DAC or a DAC stream, waits, loop. */
static md060song::Bytes random_song(unsigned c)
{
    using namespace md060song;
    Bytes b = header();
    if (rn(3) == 0) put32(b, 0x2c, 7600489);
    Bytes pcm(1 + rn(20000));
    for (unsigned i = 0; i < pcm.size(); i++) pcm[i] = (unsigned char)(128 + (int)(rn(200)) - 100);
    unsigned dac = rn(3); /* 0 none, 1 legacy 0x8n, 2 stream */
    if (dac) { b.push_back(0x67); b.push_back(0x66); b.push_back(0x00); add32(b, (unsigned)pcm.size()); b.insert(b.end(), pcm.begin(), pcm.end()); }
    if (dac == 2) {
        b.push_back(0x90); b.push_back(0); b.push_back(2); b.push_back(0); b.push_back(0x2a);
        b.push_back(0x91); b.push_back(0); b.push_back(0); b.push_back(1); b.push_back(0);
        b.push_back(0x92); b.push_back(0); add32(b, 1 + rn(44100));
    }
    unsigned loop = 0;
    unsigned events = 200 + rn(1500);
    unsigned pcmpos = 0;
    for (unsigned e = 0; e < events; e++) {
        if (e == events / 4) loop = (unsigned)b.size();
        unsigned k = rn(100);
        if (k < 45) {
            unsigned port = rn(2), ch = rn(3), sl = rn(4), r, v = rn(256);
            unsigned t = rn(14);
            static const unsigned base[] = { 0x30, 0x40, 0x50, 0x60, 0x70, 0x80, 0x90, 0xa0, 0xa4, 0xb0, 0xb4, 0x28, 0x22, 0x27 };
            r = base[t];
            if (r < 0xa0) r += ch + sl * 4; else if (r < 0xb8) r += ch;
            if (r == 0x28) { port = 0; v = (rn(16) << 4) | ch | (rn(2) << 2); }
            if (r == 0x22 || r == 0x27) { port = 0; if (r == 0x27) v &= rn(4) ? 0x3f : 0xff; }
            if (r >= 0x90 && r < 0xa0 && rn(3)) v = 0;
            if (r >= 0x40 && r < 0x50) v &= 0x7f;
            w(b, port, r, v);
        } else if (k < 55) {
            psg(b, rn(256));
        } else if (k < 60) {
            w(b, 0, 0x2b, rn(2) ? 0x80 : 0);
        } else if (k < 70) {
            if (dac == 1) {
                if (rn(8) == 0) { b.push_back(0xe0); pcmpos = rn((unsigned)pcm.size()); add32(b, pcmpos); }
                unsigned n = 1 + rn(60);
                for (unsigned i = 0; i < n && pcmpos < pcm.size(); i++, pcmpos++) b.push_back((unsigned char)(0x80 | rn(16)));
            } else if (dac == 2) {
                if (rn(3) == 0) { b.push_back(0x95); b.push_back(0); b.push_back(0); b.push_back(0); b.push_back(0); }
                else if (rn(4) == 0) { b.push_back(0x94); b.push_back(0); }
                else {
                    b.push_back(0x92); b.push_back(0); add32(b, 1 + rn(44100));
                    b.push_back(0x95); b.push_back(0); b.push_back(0); b.push_back(0); b.push_back(0);
                }
            } else w(b, 0, 0x2a, rn(256));
        } else if (k < 80) {
            b.push_back((unsigned char)(0x70 | rn(16)));
        } else if (k < 88) {
            b.push_back(rn(2) ? 0x62 : 0x63);
        } else {
            wait(b, rn(3) ? rn(3000) : rn(30000));
        }
    }
    finish(b, loop);
    (void)c;
    return b;
}

static int engine_file(const char* path, unsigned c)
{
    static const long rates[] = { 22050, 44100, 11025, 32000, 48000, 27000 };
    for (int mode = 0; mode < 3; mode++) {
        long rate = rates[rn(6)];
        bool fast = mode == 1;
        long fmrate = mode == 2 ? (long)(8000 + rn(60000)) : 0;
        Vgm_Emu ea, eb;
        Vgm_Emu* e[2] = { &ea, &eb };
        const char* err[2];
        for (int i = 0; i < 2; i++) {
            e[i]->performance_mode(fast, fmrate);
            e[i]->ignore_silence(true);
            err[i] = e[i]->set_sample_rate(rate);
            if (!err[i]) err[i] = load_vgm(*e[i], path, false);
            if (!err[i]) err[i] = e[i]->start_track(0);
            /* 64-bit hosts truncate GME's "no fade" value; keep 3 hours */
            if (!err[i]) e[i]->set_fade(3L * 3600 * 1000);
        }
        if ((err[0] == 0) != (err[1] == 0)) fail("load result", c, mode);
        if (err[0]) { if (c != ~0u) fprintf(stderr, "refused: %s\n", err[0]); return 1; }
        unsigned frames = 20000 + rn(150000);
        std::vector<short> pa(4096), pb(4096);
        for (unsigned done = 0; done < frames;) {
            unsigned n = 1 + rn(1024);
            md_ym060_enabled = md_fir060_enabled = 0; const char* x = ea.play(n * 2, &pa[0]);
            md_ym060_enabled = md_fir060_enabled = 1; const char* y = eb.play(n * 2, &pb[0]);
            if ((x == 0) != (y == 0) || memcmp(&pa[0], &pb[0], n * 4)) {
                for (unsigned i = 0; i < n * 2; i++) if (pa[i] != pb[i]) { fprintf(stderr, "%s frame %u: %d %d mode %d rate %ld\n", path, done + i / 2, pa[i], pb[i], mode, rate); break; }
                fail("engine", c, done);
            }
            unsigned fa, ta, fb, tb; bool da, db;
            ea.channel_activity(fa, ta, da); eb.channel_activity(fb, tb, db);
            if (fa != fb || ta != tb || da != db) fail("engine activity", c, done);
            if (ea.track_ended() != eb.track_ended()) fail("track end", c, done);
            for (unsigned i = 0; i < n; i++) audible += (pa[2 * i] | pa[2 * i + 1]) != 0;
            done += n; samples += n;
        }
    }
    return 0;
}

int main(int argc, char** argv)
{
    if (argc >= 4 && !strcmp(argv[1], "engine")) {
        unsigned n = (unsigned)atoi(argv[2]); rs = (unsigned)atoi(argv[3]);
        unsigned bad = 0;
        for (int f = 4; f < argc; f++) if (engine_file(argv[f], ~0u)) { fprintf(stderr, "%s: both cores refuse it\n", argv[f]); }
        for (unsigned c = 0; c < n; c++) {
            char path[64]; snprintf(path, sizeof path, "md_ym060_cmp_%u.vgm", rs & 0xffff);
            if (!md060song::save(path, random_song(c))) return 2;
            if (engine_file(path, c)) bad++;
            remove(path);
        }
        printf("PASS engine: %u songs (%u refused by both), %llu frames identical (%llu not silent)\n", n, bad, samples, audible);
        return 0;
    }
    if (argc != 3) { fprintf(stderr, "usage: md_ym060_compare N seed | md_ym060_compare engine N seed [files]\n"); return 20; }
    unsigned n = (unsigned)atoi(argv[1]); rs = (unsigned)atoi(argv[2]);
    for (unsigned c = 0; c < n; c++) if (chip_case(c)) return 2;
    printf("PASS chip: %u cases, %llu samples, %llu writes identical\n", n, samples, writes);
    return 0;
}
