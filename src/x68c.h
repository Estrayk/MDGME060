/* MDGME060 "claude060" X68000 cores (YM2151 + MSM6258) for the MC68060.
 * Interface only. x68c_ym.c is GPL-2.0-or-later (derived from MAME ym2151),
 * x68c_pcm.c is BSD-3-Clause (derived from MAME okim6258). */
#ifndef X68C_H
#define X68C_H
#ifdef __cplusplus
extern "C" {
#endif

struct X68cYM;
struct X68cPCM;

/* VGM stream state shared with src/x68_engine.cpp (send_byte()). */
struct X68cStream {
    unsigned hz, phase, start, count, index, step;
    int active, repeat, reverse;
};

int x68c_ym_tables_ok(void);
struct X68cYM *x68c_ym_create(unsigned clock, unsigned rate);
void x68c_ym_close(struct X68cYM *);
void x68c_ym_reset(struct X68cYM *);
void x68c_ym_write(struct X68cYM *, unsigned reg, unsigned data);
/* Writes left[0..n-1] and right[0..n-1]; any n. */
void x68c_ym_render(struct X68cYM *, unsigned n, int *left, int *right);
unsigned x68c_ym_activity(const struct X68cYM *);

struct X68cPCM *x68c_pcm_create(unsigned clock, unsigned flags);
void x68c_pcm_close(struct X68cPCM *);
void x68c_pcm_reset(struct X68cPCM *);
void x68c_pcm_write(struct X68cPCM *, unsigned reg, unsigned data);
unsigned x68c_pcm_rate(const struct X68cPCM *);

/* Stream feed, decoder clocking, (fm*4 + pcm*7)/8 mix and 16-bit clamp for
 * n output samples, writing interleaved stereo to out. */
void x68c_pcm_mix(struct X68cPCM *, struct X68cStream *, const unsigned char *bank,
                  unsigned rate, unsigned *oki_phase, unsigned oki_hz,
                  int *pcm_l, int *pcm_r, const int *left, const int *right,
                  short *out, unsigned n);
/* 16-bit clamp only (YM2151 without MSM6258). */
void x68c_clip(const int *left, const int *right, short *out, unsigned n);

#ifdef __cplusplus
}
#endif
#endif
