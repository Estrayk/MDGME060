/* Synthetic Neo Geo (YM2610) VGM songs for the neo060 tests and bench.
 * SPDX-License-Identifier: MIT */
#ifndef NEO060_SONG_H
#define NEO060_SONG_H
#include <vector>
#include <stdio.h>
#include <string.h>
#include <stdint.h>

namespace neo060song {

typedef std::vector<unsigned char> Bytes;
static inline void put32(Bytes& b, unsigned p, unsigned v) { for (int i = 0; i < 4; i++) b[p + i] = (unsigned char)(v >> (8 * i)); }
static inline void add32(Bytes& b, unsigned v) { for (int i = 0; i < 4; i++) b.push_back((unsigned char)(v >> (8 * i))); }
static inline void w(Bytes& b, unsigned port, unsigned r, unsigned v) { b.push_back((unsigned char)(0x58 + port)); b.push_back((unsigned char)r); b.push_back((unsigned char)v); }
static inline void wait(Bytes& b, unsigned n) { while (n) { unsigned k = n > 65535 ? 65535 : n; b.push_back(0x61); b.push_back((unsigned char)k); b.push_back((unsigned char)(k >> 8)); n -= k; } }
static inline void rom(Bytes& b, unsigned type, unsigned size, unsigned at, const Bytes& data)
{
    b.push_back(0x67); b.push_back(0x66); b.push_back((unsigned char)type); add32(b, (unsigned)data.size() + 8);
    add32(b, size); add32(b, at); b.insert(b.end(), data.begin(), data.end());
}
static inline Bytes header()
{
    Bytes b(0x100, 0);
    memcpy(&b[0], "Vgm ", 4);
    put32(b, 0x08, 0x171); put32(b, 0x34, 0x100 - 0x34);
    put32(b, 0x4c, 8000000);
    return b;
}
static inline void finish(Bytes& b, unsigned loop)
{
    b.push_back(0x66);
    put32(b, 0x04, (unsigned)b.size() - 4);
    if (loop) put32(b, 0x1c, loop - 0x1c);
}
static inline bool save(const char* path, const Bytes& b)
{
    FILE* f = fopen(path, "wb");
    if (!f) return false;
    bool ok = fwrite(&b[0], 1, b.size(), f) == b.size();
    return fclose(f) == 0 && ok;
}

/* FM channel c in 0..3 maps to YM2610 channels 1,2 (port 0) and 1,2 (port 1). */
static inline unsigned fm_port(unsigned c) { return c >> 1; }
static inline unsigned fm_off(unsigned c) { return 1 + (c & 1); }
static inline unsigned fm_keych(unsigned c) { return (c >> 1) * 4 + 1 + (c & 1); }

static inline void fm_patch(Bytes& b, unsigned c, unsigned alg, unsigned fb, unsigned lfo_sens)
{
    unsigned p = fm_port(c), o = fm_off(c);
    for (unsigned s = 0; s < 4; s++) {
        unsigned r = o + s * 4;
        w(b, p, 0x30 + r, 0x01 + s);
        w(b, p, 0x40 + r, s == 3 ? 0x08 : 0x20 + c * 4);
        w(b, p, 0x50 + r, 0x1f);
        w(b, p, 0x60 + r, (lfo_sens ? 0x80 : 0) | (0x08 + s));
        w(b, p, 0x70 + r, 0x04);
        w(b, p, 0x80 + r, 0x27);
        w(b, p, 0x90 + r, 0);
    }
    w(b, p, 0xb0 + o, (fb << 3) | alg);
    w(b, p, 0xb4 + o, 0xc0 | lfo_sens);
}
static inline void fm_note(Bytes& b, unsigned c, unsigned block, unsigned fnum)
{
    unsigned p = fm_port(c), o = fm_off(c);
    w(b, 0, 0x28, fm_keych(c));                       /* key off */
    w(b, p, 0xa4 + o, (block << 3) | (fnum >> 8));
    w(b, p, 0xa0 + o, fnum & 0xff);
    w(b, 0, 0x28, 0xf0 | fm_keych(c));                /* key on */
}

/* Bench song. heavy: LFO on, SSG noise and envelope, ADPCM-B always on.
 * timers: timers A and B left running, as sound drivers do. */
static inline Bytes bench_song(bool heavy, bool timers = false)
{
    Bytes b = header();
    unsigned seed = 11;
    Bytes a(0x40000), bb(0x40000);
    for (size_t i = 0; i < a.size(); i++) { seed = seed * 1103515245u + 12345u; a[i] = (unsigned char)(seed >> 16); bb[i] = (unsigned char)(seed >> 8); }
    rom(b, 0x82, 0x100000, 0, a);
    rom(b, 0x83, 0x100000, 0, bb);
    static const unsigned algs[4] = {4, 7, 2, 5};
    for (unsigned c = 0; c < 4; c++) fm_patch(b, c, algs[c], c == 0 ? 6 : 3, heavy ? 0x33 : 0);
    w(b, 0, 0x22, heavy ? 0x0b : 0x00);
    if (timers) {            /* timers A and B running, as sound drivers leave them */
        w(b, 0, 0x24, 0xc0); w(b, 0, 0x25, 0x00); w(b, 0, 0x26, 0xd0);
        w(b, 0, 0x27, 0x3f);
    }
    /* SSG: three tones, moderate volume */
    w(b, 0, 0x07, heavy ? 0x30 : 0x38);
    w(b, 0, 0x06, 0x0c);
    for (unsigned k = 0; k < 3; k++) w(b, 0, 0x08 + k, heavy && k == 2 ? 0x10 : 0x0a);
    if (heavy) { w(b, 0, 0x0b, 0x40); w(b, 0, 0x0c, 0x00); w(b, 0, 0x0d, 0x0e); }
    /* ADPCM-A: total level and per-channel level/pan */
    w(b, 1, 0x01, 0x3f);
    for (unsigned k = 0; k < 6; k++) w(b, 1, 0x08 + k, 0xc0 | 0x1a);
    /* ADPCM-B setup */
    w(b, 0, 0x11, 0xc0); w(b, 0, 0x1b, 0xc0);
    w(b, 0, 0x19, 0x00); w(b, 0, 0x1a, 0x40);
    static const unsigned fn[16] = {617, 654, 693, 734, 778, 824, 873, 925, 980, 1038, 1100, 1165, 1234, 1308, 1386, 1468};
    for (unsigned step = 0; step < 256; step++) {
        for (unsigned c = 0; c < 4; c++)
            if (!((step + c) % (1 + c % 3))) fm_note(b, c, 3 + (c & 1), fn[(step * 3 + c * 5) & 15]);
        for (unsigned k = 0; k < 3; k++) {
            unsigned per = 200 + ((step * 7 + k * 50) & 255);
            w(b, 0, k * 2, per & 0xff); w(b, 0, k * 2 + 1, per >> 8);
        }
        if (step % 2 == 0) {                       /* drum hits on ADPCM-A */
            unsigned ch = (step / 2) % 6, start = ((step * 37) & 0x3ff) * 1;
            w(b, 1, 0x10 + ch, start & 0xff); w(b, 1, 0x18 + ch, start >> 8);
            w(b, 1, 0x20 + ch, (start + 0x18) & 0xff); w(b, 1, 0x28 + ch, (start + 0x18) >> 8);
            w(b, 1, 0x00, 1u << ch);
        }
        if (heavy || step % 16 == 0) {             /* ADPCM-B phrase */
            unsigned start = (step * 13) & 0xfff;
            w(b, 0, 0x12, start & 0xff); w(b, 0, 0x13, start >> 8);
            w(b, 0, 0x14, (start + 0x100) & 0xff); w(b, 0, 0x15, (start + 0x100) >> 8);
            w(b, 0, 0x10, 0x01); w(b, 0, 0x10, 0x80);
        }
        wait(b, 44100 / 8);
    }
    finish(b, 0);
    return b;
}

} /* namespace neo060song */
#endif
