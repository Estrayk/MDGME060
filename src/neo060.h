/* MDGME060 "claude060" Neo Geo core (YM2610 + SSG) for the MC68060.
 * Interface only; src/neo060.c is GPL-2.0-or-later (derived from MAME fm.c).
 * Same calls and meaning as src/neo_core.h. */
#ifndef NEO060_H
#define NEO060_H
#ifdef __cplusplus
extern "C" {
#endif
struct Neo060;
int neo060_tables_ok(void);
struct Neo060 *neo060_open(unsigned clock, unsigned rate, unsigned rom_a, unsigned rom_b);
void neo060_close(struct Neo060 *);
void neo060_reset(struct Neo060 *);
void neo060_activity(const struct Neo060 *, unsigned *, unsigned *);
void neo060_gain(struct Neo060 *, unsigned fm, unsigned ssg, unsigned gain);
void neo060_write(struct Neo060 *, unsigned port, unsigned reg, unsigned data);
void neo060_rom(struct Neo060 *, unsigned bank, unsigned offset, unsigned length, const unsigned char *data);
/* n <= 256 per call, like neo_core_render(); l and r receive the mix */
void neo060_render(struct Neo060 *, unsigned n, int *l, int *r);
#ifdef __cplusplus
}
#endif
#endif
