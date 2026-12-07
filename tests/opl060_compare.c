/* Differential test: OPL2 core "claude060" (src/opl060.c) against
 * vendor/adplug/fmopl.c YM3812UpdateOne().
 *   opl060_compare N seed
 * SPDX-License-Identifier: MIT */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "fmopl.h"
#include "opl060.h"

static unsigned rs;
static unsigned rnd(void) { rs = rs * 1103515245u + 12345u; return (rs >> 16) & 0x7fff; }
static unsigned rn(unsigned n) { return (unsigned)((((unsigned long)rnd() << 15) | rnd()) % n); }
static unsigned long long samples, writes, audible;
static const int slot_off[18] = { 0,1,2,3,4,5,8,9,10,11,12,13,16,17,18,19,20,21 };

static void wr(FM_OPL* a, FM_OPL* b, int r, int v)
{
    OPLWrite(a, 0, r); OPLWrite(a, 1, v);
    opl060_OPLWrite(b, 0, r); opl060_OPLWrite(b, 1, v);
    writes++;
}

static void rand_write(FM_OPL* a, FM_OPL* b, unsigned profile)
{
    unsigned k = rn(100), ch = rn(9), s = slot_off[rn(18)], v = rnd() & 255, r;
    if (k < 20) { r = 0xb0 + ch; v = (rn(2) << 5) | rn(32); }
    else if (k < 32) r = 0xa0 + ch;
    else if (k < 44) { r = 0x40 + s; if (rn(3)) v &= 0x3f | (rn(4) << 6); }
    else if (k < 54) r = 0x60 + s;
    else if (k < 62) r = 0x80 + s;
    else if (k < 72) r = 0x20 + s;
    else if (k < 78) { r = 0xe0 + s; v &= 3; }
    else if (k < 84) r = 0xc0 + ch;
    else if (k < 90) { r = 0xbd; if (!(profile & 1)) v &= 0xdf; }
    else if (k < 93) { r = 0x01; v = rn(2) ? 0x20 : rnd() & 255; }
    else if (k < 95) r = 0x08;
    else if (k < 97) r = 0x02 + rn(3);
    else r = rnd() & 255;
    wr(a, b, (int)r, (int)v);
}

int main(int argc, char** argv)
{
    static const int rates[] = { 8000, 11025, 16000, 22050, 32000, 44100, 48000, 49716 };
    static const int clocks[] = { 3579545, 3600000, 4000000, 3000000 };
    unsigned n, c;
    if (argc != 3) { fprintf(stderr, "usage: opl060_compare N seed\n"); return 20; }
    n = (unsigned)atoi(argv[1]); rs = (unsigned)atoi(argv[2]);
    for (c = 0; c < n; c++) {
        int rate = rn(4) ? rates[rn(8)] : 8000 + (int)rn(42000);
        int clock = clocks[rn(4)];
        unsigned profile = rn(4), steps = 30 + rn(200), st;
        FM_OPL* a = OPLCreate(OPL_TYPE_YM3812, clock, rate);
        FM_OPL* b = opl060_OPLCreate(OPL_TYPE_YM3812, clock, rate);
        static short pa[8192], pb[8192];
        if (!a || !b) { fprintf(stderr, "create failed\n"); return 2; }
        OPLResetChip(a); opl060_OPLResetChip(b);
        if (rn(2)) wr(a, b, 1, 0x20);
        for (st = 0; st < steps; st++) {
            unsigned nw = rn(4) == 0 ? rn(40) : rn(6), i, len, seed;
            for (i = 0; i < nw; i++) rand_write(a, b, profile);
            if (rn(300) == 0) { OPLResetChip(a); opl060_OPLResetChip(b); }
            if (rn(150) == 0) { a->amsCnt = b->amsCnt = (int)(rnd() << 17); }
            len = rn(5) == 0 ? 1 + rn(4) : rn(3) == 0 ? 1 + rn(8000) : 1 + rn(700);
            seed = rnd();
            srand(seed); YM3812UpdateOne(a, pa, (int)len);
            srand(seed); opl060_update(b, pb, (int)len);
            if (memcmp(pa, pb, len * 2)) {
                for (i = 0; i < len; i++) if (pa[i] != pb[i]) { fprintf(stderr, "case %u step %u sample %u: %d %d (rate %d clock %d rhythm %d)\n", c, st, i, pa[i], pb[i], rate, clock, a->rhythm); break; }
                return 1;
            }
            {
                unsigned ma, da, mb, db; int ra, rb;
                MD_OPLActivity(a, &ma, &da, &ra); opl060_MD_OPLActivity(b, &mb, &db, &rb);
                if (ma != mb || da != db || ra != rb) { fprintf(stderr, "activity differs case %u step %u\n", c, st); return 1; }
            }
            for (i = 0; i < len; i++) audible += pa[i] != 0;
            samples += len;
        }
        OPLDestroy(a); opl060_OPLDestroy(b);
    }
    printf("PASS chip: %u cases, %llu samples (%llu not silent), %llu writes identical\n", n, samples, audible, writes);
    return 0;
}
