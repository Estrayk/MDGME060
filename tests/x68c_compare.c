/* Differential test: "claude060" cores against the "jarek" cores.
 * Random register streams and block sizes; every output sample, the
 * activity mask and the final mixed 16-bit stream must match exactly.
 * SPDX-License-Identifier: MIT */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include "x68_cores.h"
#include "x68c.h"

static uint32_t rng_state = 1;
static uint32_t rnd(void) { uint32_t x = rng_state; x ^= x << 13; x ^= x >> 17; x ^= x << 5; return rng_state = x; }
static uint32_t rn(uint32_t n) { return rnd() % n; }

static unsigned long long samples_checked, writes_done;

static void fail(const char *what, unsigned seed, unsigned ev, unsigned i, long a, long b)
{
    fprintf(stderr, "MISMATCH %s seed=%u event=%u sample=%u ref=%ld new=%ld\n", what, seed, ev, i, a, b);
    exit(1);
}

static void ym_write_random(void *ref, struct X68cYM *nw, int csm_ok)
{
    unsigned r, v = rn(256), k = rn(100);
    if (k < 25) { r = 0x08; v = (rn(16) << 3) | rn(8); }
    else if (k < 55) r = 0x40 + rn(0xc0);
    else if (k < 67) r = 0x20 + rn(0x20);
    else if (k < 72) { static const unsigned l[] = {0x18, 0x19, 0x19, 0x1b}; r = l[rn(4)]; }
    else if (k < 75) r = 0x0f;
    else if (k < 77) { r = 0x01; v = rn(8) == 0 ? 2 : 0; }
    else if (k < 80 && csm_ok) { static const unsigned t[] = {0x10, 0x11, 0x12, 0x14}; r = t[rn(4)]; }
    else if (k < 90) { r = 0x60 + rn(0x20); v = rn(128); }      /* TL */
    else if (k < 95) { r = 0x28 + rn(16); }                      /* KC/KF */
    else r = rn(256);
    x68_ym_write(ref, r, v);
    x68c_ym_write(nw, r, v);
    writes_done++;
}

/* A musical setup: all channels with ordinary envelopes, then note events. */
static void ym_patch(void *ref, struct X68cYM *nw)
{
    unsigned ch, op;
    for (ch = 0; ch < 8; ch++)
    {
        unsigned w[][2] = {
            {0x20 + ch, 0xc0 | (rn(8) << 3) | rn(8)},
            {0x28 + ch, rn(128)}, {0x30 + ch, rn(64) << 2},
            {0x38 + ch, rn(4) ? 0 : rn(256)} };
        unsigned i;
        for (i = 0; i < 4; i++) { x68_ym_write(ref, w[i][0], w[i][1]); x68c_ym_write(nw, w[i][0], w[i][1]); }
        for (op = 0; op < 4; op++)
        {
            unsigned base = ch + op * 8;
            unsigned regs[][2] = {
                {0x40 + base, rn(128)}, {0x60 + base, rn(4) ? rn(40) : rn(128)},
                {0x80 + base, (rn(4) << 6) | (16 + rn(16))}, {0xa0 + base, (rn(8) ? 0 : 0x80) | rn(32)},
                {0xc0 + base, (rn(4) << 6) | (rn(3) ? 0 : rn(32))}, {0xe0 + base, rn(256)} };
            for (i = 0; i < 6; i++) { x68_ym_write(ref, regs[i][0], regs[i][1]); x68c_ym_write(nw, regs[i][0], regs[i][1]); }
        }
    }
}

static void test_ym(unsigned seed)
{
    static const unsigned rates[] = {22050, 44100, 48000, 11025, 8000, 15625, 32000, 22050, 44100};
    static const unsigned clocks[] = {4000000, 3579545, 4000000, 4096000};
    unsigned rate = (seed % 7 == 0) ? 8000 + rn(40001) : rates[rn(9)];
    unsigned clock = (seed % 5 == 0) ? 1000000 + rn(7000000) : clocks[rn(4)];
    if (seed % 11 == 0) { rate = 48000; clock = 3072000; }   /* scaler exactly 1.0 */
    void *ref = x68_ym_create(clock, rate);
    struct X68cYM *nw = x68c_ym_create(clock, rate);
    static int la[4096], ra[4096], lb[4096], rb[4096];
    unsigned ev, events = 60 + rn(200), i;
    int musical = rn(3) != 0, csm_ok = rn(4) == 0;
    if (!ref || !nw) { fprintf(stderr, "alloc\n"); exit(2); }
    if (musical) ym_patch(ref, nw);
    if (rn(3) == 0) { /* LFO on */
        unsigned w[][2] = {{0x18, rn(256)}, {0x19, rn(128)}, {0x19, 0x80 | rn(128)}, {0x1b, rn(4)}};
        for (i = 0; i < 4; i++) { x68_ym_write(ref, w[i][0], w[i][1]); x68c_ym_write(nw, w[i][0], w[i][1]); }
    }
    if (rn(6) == 0) { unsigned v = 0x80 | rn(32); x68_ym_write(ref, 0x0f, v); x68c_ym_write(nw, 0x0f, v); }
    for (ev = 0; ev < events; ev++)
    {
        unsigned n, w = musical ? rn(4) : 1 + rn(6);
        if (musical && rn(2)) {          /* note on/off */
            unsigned ch = rn(8), v = ch | (rn(4) ? 0x78 : rn(16) << 3);
            x68_ym_write(ref, 0x08, v); x68c_ym_write(nw, 0x08, v);
            if (rn(2)) { unsigned kc = 0x28 + ch, x = rn(128); x68_ym_write(ref, kc, x); x68c_ym_write(nw, kc, x); }
        }
        while (w--) ym_write_random(ref, nw, csm_ok);
        if (rn(500) == 0) { x68_ym_reset(ref); x68c_ym_reset(nw); }
        n = rn(10) == 0 ? 1 + rn(4096) : 1 + rn(300);
        if (rn(4) == 0) n = 1 + rn(3);
        x68_ym_render(ref, n, la, ra);
        x68c_ym_render(nw, n, lb, rb);
        for (i = 0; i < n; i++)
        {
            if (la[i] != lb[i]) fail("ym left", seed, ev, i, la[i], lb[i]);
            if (ra[i] != rb[i]) fail("ym right", seed, ev, i, ra[i], rb[i]);
        }
        if (x68_ym_activity(ref) != x68c_ym_activity(nw))
            fail("ym activity", seed, ev, 0, x68_ym_activity(ref), x68c_ym_activity(nw));
        samples_checked += n;
    }
    x68_ym_close(ref);
    x68c_ym_close(nw);
}

/* Reference: the per-sample loop of x68_engine_render() for "jarek". */
struct RefStream { unsigned hz, phase, start, count, index, step; int active, repeat, reverse; };
static void ref_send(void *oki, struct RefStream *s, const unsigned char *bank)
{
    unsigned index;
    if (!s->active) return;
    index = s->reverse ? s->count - 1 - s->index : s->index;
    x68_oki_write(oki, 1, bank[s->start + index * s->step]);
    if (++s->index == s->count) { if (s->repeat) s->index = 0; else s->active = 0; }
}
static short clip(int n) { return n > 32767 ? 32767 : n < -32768 ? -32768 : (short)n; }

static void test_pcm(unsigned seed)
{
    static unsigned char bank[65536];
    static int fl[4096], fr[4096];
    static short oa[8192], ob[8192];
    unsigned rate = rn(3) ? 22050 : 8000 + rn(40001);
    unsigned clock = rn(2) ? 8000000 : 4000000 + rn(12000000);
    unsigned flags = rn(4) | 4 | (rn(2) ? 8 : 0);
    void *ro = x68_oki_create(clock, flags);
    struct X68cPCM *no = x68c_pcm_create(clock, flags);
    struct RefStream rs; struct X68cStream ns;
    unsigned rph = 0, nph = 0, rhz = x68_oki_rate(ro), nhz = x68c_pcm_rate(no);
    int rpl = 0, rpr = 0, npl = 0, npr = 0;
    unsigned ev, i, events = 50 + rn(200);
    if (!ro || !no) { fprintf(stderr, "alloc\n"); exit(2); }
    for (i = 0; i < sizeof bank; i++) bank[i] = (unsigned char)rnd();
    memset(&rs, 0, sizeof rs); memset(&ns, 0, sizeof ns);
    if (rhz != nhz) fail("pcm rate", seed, 0, 0, rhz, nhz);
    for (ev = 0; ev < events; ev++)
    {
        unsigned k = rn(100), n;
        if (k < 30) {           /* control: play/stop/record */
            static const unsigned c[] = {2, 2, 1, 0, 6, 3, 4, 2};
            unsigned v = c[rn(8)] | (rn(8) == 0 ? rn(256) : 0);
            x68_oki_write(ro, 0, v); x68c_pcm_write(no, 0, v);
            if ((v & 1) || !(v & 2)) rpl = rpr = npl = npr = 0;
        } else if (k < 40) {
            unsigned v = rn(4);
            x68_oki_write(ro, 2, v); x68c_pcm_write(no, 2, v);
            if (v & 2) rpl = npl = 0;
            if (v & 1) rpr = npr = 0;
        } else if (k < 45) {
            unsigned v = rn(4); x68_oki_write(ro, 0x0c, v); x68c_pcm_write(no, 0x0c, v);
        } else if (k < 48) {
            unsigned r = 8 + rn(4), v = rn(256); x68_oki_write(ro, r, v); x68c_pcm_write(no, r, v);
        } else if (k < 55) {
            unsigned v = rn(256); x68_oki_write(ro, 1, v); x68c_pcm_write(no, 1, v);
        } else if (k < 75) {    /* (re)start a stream */
            unsigned step = 1 + rn(3), count = 1 + rn(4000), start = rn(65536 - count * step);
            rs.hz = ns.hz = 4000 + rn(30000);
            rs.start = ns.start = start; rs.count = ns.count = count; rs.step = ns.step = step;
            rs.index = ns.index = 0; rs.phase = ns.phase = 0;
            rs.repeat = ns.repeat = rn(2); rs.reverse = ns.reverse = rn(2); rs.active = ns.active = 1;
            ref_send(ro, &rs, bank);
            { /* same first byte through the new path */
                unsigned ix = ns.reverse ? ns.count - 1 - ns.index : ns.index;
                x68c_pcm_write(no, 1, bank[ns.start + ix * ns.step]);
                if (++ns.index == ns.count) { if (ns.repeat) ns.index = 0; else ns.active = 0; }
            }
        } else if (k < 80) {
            rs.active = ns.active = 0;
        } else if (k < 81) {
            x68_oki_reset(ro); x68c_pcm_reset(no);
        }
        rhz = x68_oki_rate(ro); nhz = x68c_pcm_rate(no);
        if (rhz != nhz) fail("pcm rate", seed, ev, 0, rhz, nhz);
        if (!rhz || rhz > 192000) continue;
        n = 1 + rn(rn(8) ? 256 : 4096);
        for (i = 0; i < n; i++) { fl[i] = (int)(rnd() % 200001) - 100000; fr[i] = (int)(rnd() % 200001) - 100000; }
        for (i = 0; i < n; i++)
        {
            int l = fl[i], r = fr[i];
            if (rs.active) { rs.phase += rs.hz; while (rs.active && rs.phase >= rate) { rs.phase -= rate; ref_send(ro, &rs, bank); } }
            rph += rhz; while (rph >= rate) { rph -= rate; x68_oki_sample(ro, &rpl, &rpr); }
            l = (l * 4 + rpl * 7) / 8; r = (r * 4 + rpr * 7) / 8;
            oa[i*2] = clip(l); oa[i*2+1] = clip(r);
        }
        x68c_pcm_mix(no, &ns, bank, rate, &nph, nhz, &npl, &npr, fl, fr, ob, n);
        for (i = 0; i < n * 2; i++) if (oa[i] != ob[i]) fail("pcm mix", seed, ev, i, oa[i], ob[i]);
        if (rpl != npl || rpr != npr || rph != nph) fail("pcm state", seed, ev, 0, rpl, npl);
        if (rs.active != ns.active || rs.index != ns.index || rs.phase != ns.phase) fail("stream state", seed, ev, 0, rs.index, ns.index);
        samples_checked += n;
    }
    x68_oki_close(ro);
    x68c_pcm_close(no);
}

int main(int argc, char **argv)
{
    unsigned cases = argc > 1 ? (unsigned)atoi(argv[1]) : 2000, seed;
    unsigned first = argc > 2 ? (unsigned)atoi(argv[2]) : 1;
    { void *t = x68_ym_create(4000000, 22050); x68_ym_close(t); } /* builds the reference tables */
    if (!x68_ym_tables_ok() || !x68c_ym_tables_ok()) { fprintf(stderr, "table self-check failed\n"); return 1; }
    for (seed = first; seed < first + cases; seed++)
    {
        rng_state = seed * 2654435761u + 12345;
        test_ym(seed);
        rng_state = seed * 2246822519u + 777;
        test_pcm(seed);
    }
    printf("OK: %u cases, %llu samples, %llu YM2151 writes identical\n", cases, samples_checked, writes_done);
    return 0;
}
