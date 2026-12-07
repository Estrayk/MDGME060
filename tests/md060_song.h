/* Synthetic Mega Drive (YM2612 + SN76489) VGM songs for the md060 tests and
 * bench. SPDX-License-Identifier: MIT */
#ifndef MD060_SONG_H
#define MD060_SONG_H
#include <vector>
#include <stdio.h>
#include <string.h>

namespace md060song {

typedef std::vector<unsigned char> Bytes;
static inline void put32(Bytes& b, unsigned p, unsigned v) { for (int i = 0; i < 4; i++) b[p + i] = (unsigned char)(v >> (8 * i)); }
static inline void add32(Bytes& b, unsigned v) { for (int i = 0; i < 4; i++) b.push_back((unsigned char)(v >> (8 * i))); }
static inline void w(Bytes& b, unsigned port, unsigned r, unsigned v) { b.push_back((unsigned char)(0x52 + port)); b.push_back((unsigned char)r); b.push_back((unsigned char)v); }
static inline void psg(Bytes& b, unsigned v) { b.push_back(0x50); b.push_back((unsigned char)v); }
static inline void wait(Bytes& b, unsigned n) { while (n) { unsigned k = n > 65535 ? 65535 : n; b.push_back(0x61); b.push_back((unsigned char)k); b.push_back((unsigned char)(k >> 8)); n -= k; } }
static inline Bytes header()
{
    Bytes b(0x40, 0);
    memcpy(&b[0], "Vgm ", 4);
    put32(b, 0x08, 0x150); put32(b, 0x34, 0x40 - 0x34);
    put32(b, 0x0c, 3579545); put32(b, 0x2c, 7670454);
    b[0x28] = 9; b[0x2a] = 16;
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
static inline unsigned port(unsigned c) { return c / 3; }
static inline unsigned off(unsigned c) { return c % 3; }
static inline unsigned keych(unsigned c) { return (c / 3) * 4 + c % 3; }

static inline void fm_patch(Bytes& b, unsigned c, unsigned alg, unsigned fb, unsigned ams, unsigned ssg)
{
    unsigned p = port(c), o = off(c);
    for (unsigned s = 0; s < 4; s++) {
        unsigned r = o + s * 4;
        w(b, p, 0x30 + r, 0x01 + s);
        w(b, p, 0x40 + r, s == 3 ? 0x08 : 0x20 + c * 3);
        w(b, p, 0x50 + r, 0x1f);
        w(b, p, 0x60 + r, (ams ? 0x80 : 0) | (0x08 + s));
        w(b, p, 0x70 + r, 0x04);
        w(b, p, 0x80 + r, 0x27);
        w(b, p, 0x90 + r, s == 3 ? ssg : 0);
    }
    w(b, p, 0xb0 + o, (fb << 3) | alg);
    w(b, p, 0xb4 + o, 0xc0 | ams);
}
static inline void fm_note(Bytes& b, unsigned c, unsigned block, unsigned fnum)
{
    unsigned p = port(c), o = off(c);
    w(b, 0, 0x28, keych(c));
    w(b, p, 0xa4 + o, (block << 3) | (fnum >> 8));
    w(b, p, 0xa0 + o, fnum & 0xff);
    w(b, 0, 0x28, 0xf0 | keych(c));
}

/* kind 0: 6 FM voices + 3 PSG tones + noise.
 * kind 1 (dac): 5 FM voices + DAC drums (legacy 0x8n) + PSG.
 * kind 2 (heavy): LFO, SSG-EG, DAC, PSG noise.
 * kind 3 (stream): DAC drums through stream commands 0x90-0x95. */
static inline Bytes bench_song(int kind)
{
    Bytes b = header();
    unsigned seed = 7;
    Bytes pcm(8192);
    for (unsigned i = 0; i < pcm.size(); i++) {
        seed = seed * 1103515245u + 12345u;
        int env = 127 - (int)(i % 4096) / 33;
        pcm[i] = (unsigned char)(128 + ((int)((seed >> 16) & 255) - 128) * env / 128);
    }
    bool dac = kind >= 1;
    if (dac) {
        b.push_back(0x67); b.push_back(0x66); b.push_back(0x00); add32(b, (unsigned)pcm.size());
        b.insert(b.end(), pcm.begin(), pcm.end());
    }
    if (kind == 3) {
        b.push_back(0x90); b.push_back(0); b.push_back(2); b.push_back(0); b.push_back(0x2a);
        b.push_back(0x91); b.push_back(0); b.push_back(0); b.push_back(1); b.push_back(0);
        b.push_back(0x92); b.push_back(0); add32(b, 16000);
    }
    w(b, 0, 0x22, kind == 2 ? 0x0b : 0x00);
    w(b, 0, 0x27, 0x00);
    unsigned voices = dac ? 5 : 6;
    for (unsigned c = 0; c < voices; c++)
        fm_patch(b, c, (c * 3 + 1) & 7, c & 7, kind == 2 ? 0x33 : 0, kind == 2 && c == 1 ? 0x0a : 0);
    w(b, 0, 0x2b, dac ? 0x80 : 0x00);
    if (dac) w(b, 1, 0xb6, 0xc0);
    unsigned loop = (unsigned)b.size();
    static const unsigned notes[] = { 0x269, 0x28e, 0x2b5, 0x2de, 0x30a, 0x338, 0x369, 0x39d, 0x3d4, 0x40e, 0x44c, 0x48d };
    for (unsigned step = 0; step < 64; step++) {
        for (unsigned c = 0; c < voices; c++)
            if ((step + c) % (c + 2) == 0) fm_note(b, c, 3 + (c & 1) + (step & 1), notes[(step * 5 + c * 7) % 12]);
        psg(b, 0x80 | ((step * 37) & 15)); psg(b, (step * 3 + 8) & 63);
        psg(b, 0x90 | (step & 7));
        psg(b, 0xa0 | ((step * 11) & 15)); psg(b, (step + 20) & 63);
        psg(b, 0xb0 | ((step >> 1) & 7));
        psg(b, 0xc0 | 5); psg(b, 0x10);
        psg(b, 0xd0 | ((step * 3) & 15));
        if (kind == 2 || (step & 3) == 0) { psg(b, 0xe0 | (step & 7)); psg(b, 0xf0 | ((step * 5) & 15)); }
        else psg(b, 0xff);
        /* one step = 1/8 s = 5512 samples at 44100 */
        if (kind == 3) {
            if ((step & 1) == 0) { b.push_back(0x95); b.push_back(0); b.push_back(0); b.push_back(0); b.push_back(0); }
            wait(b, 5512);
        } else if (dac) {
            b.push_back(0xe0); add32(b, (step & 1) * 4096);
            unsigned left = 5512, n = 0;
            while (left) {
                unsigned d = n < 2700 ? 2 : 15;
                if (d > left) d = left;
                b.push_back((unsigned char)(0x80 | d)); left -= d; n++;
            }
        } else wait(b, 5512);
    }
    finish(b, loop);
    return b;
}

} // namespace md060song
#endif
