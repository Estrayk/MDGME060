// license:GPL-2.0+
// copyright-holders:Jarek Burczynski,Tatsuyuki Satoh
/*
 * MDGME060 "claude060" Neo Geo core: YM2610 (FM, ADPCM-A, ADPCM-B, SSG)
 * for the MC68060 without FPU.
 *
 * FM and ADPCM-A: the model, ROM tables, envelope generator, SSG-EG, LFO,
 * timers, CSM and register behaviour are those of the MAME/libvgm OPN core
 * (vendor/libvgm/emu/cores/fmopn.c, by Jarek Burczynski and Tatsuyuki Satoh)
 * as MDGME060 builds it (NEO_NARROW, NEO_COMPACT, NEO_DATA_ALIGN,
 * NEO_PCM_TABLES, NEO_PCM_ALIGN). Every arithmetic step is kept, so the
 * output is intended to be bit-identical; tests/neo060_compare.cpp checks
 * this against core "mame".
 * ADPCM-B uses vendor/libvgm/emu/cores/ymdeltat.c unchanged, and the SSG
 * uses EMU2149 (src/neo_ssg.c) unchanged, driven exactly as src/neo_core.c
 * drives them. The final mix is the one of src/neo_core.c.
 *
 * What changes is the order of work, chosen for the 68060:
 *  - Chip-wide per-sample values (LFO AM/PM, envelope clock ticks, timer A)
 *    are computed once per block into small arrays.
 *  - Each FM channel is then rendered for the whole block with its state in
 *    local variables, by a loop specialised for its algorithm: no routing
 *    pointers, no per-operator "silent" tests (the attenuation is clamped
 *    where the tables give exactly 0), one compare per sample for the
 *    envelope clock (the next tick that can change an operator is computed
 *    directly), phase steps with LFO PM computed once per run of samples
 *    with the same PM value.
 *  - The timer A step (int)(freqbase*4096), a double expression the
 *    original evaluates on every sample while timer A runs, is computed
 *    once: same value, no soft-float call per sample.
 *  - Rare cases (SSG-EG, channel 3 in 3-slot mode with PM, CSM) run a
 *    straight per-sample path that follows the original step by step.
 *  - ADPCM-A channels are decoded per channel per block with their state
 *    in locals.
 */
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#define _USE_MATH_DEFINES
#include <math.h>
#include "../vendor/libvgm/emu/cores/ymdeltat.h"
#include "../vendor/libvgm/emu/cores/ayintf.h"
#include "../vendor/libvgm/emu/cores/emu2149_private.h"
#include "neo060.h"

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

/* libvgm's own integer types, so pointers passed to ymdeltat.c and EMU2149
 * have exactly the types those files were compiled with. */
typedef UINT8 U8;
typedef INT8 S8;
typedef UINT16 U16;
typedef INT16 S16;
typedef UINT32 U32;
typedef INT32 S32;
typedef UINT64 U64;
typedef INT64 S64;

#if defined(__GNUC__)
#define N_INLINE static inline __attribute__((always_inline))
#define N_NOINLINE static __attribute__((noinline))
#else
#define N_INLINE static inline
#define N_NOINLINE static
#endif

#define FREQ_SH     16
#define EG_SH       16
#define LFO_SH      24
#define FREQ_MASK   ((1<<FREQ_SH)-1)
#define ENV_BITS    10
#define ENV_LEN     (1<<ENV_BITS)
#define ENV_STEP    (128.0/ENV_LEN)
#define MAX_ATT_INDEX (ENV_LEN-1)
#define MIN_ATT_INDEX (0)
#define EG_ATT 4
#define EG_DEC 3
#define EG_SUS 2
#define EG_REL 1
#define EG_OFF 0
#define SIN_BITS    10
#define SIN_LEN     (1<<SIN_BITS)
#define TL_RES_LEN  (256)
#define TL_TAB_LEN  (13*2*TL_RES_LEN)
#define ENV_QUIET   (TL_TAB_LEN>>3)
#define QUIET4      (ENV_QUIET<<2)
#define RATE_STEPS  (8)
#define SLOT1 0
#define SLOT2 2
#define SLOT3 1
#define SLOT4 3
#define OUTD_RIGHT  1
#define OUTD_LEFT   2
#define OUTD_CENTER 3
#define ADPCM_SHIFT (16)
#define ADPCMA_ADDRESS_SHIFT 8
#define N_BLOCK 256

static const UINT8 eg_inc[19*RATE_STEPS]={
 0,1, 0,1, 0,1, 0,1,
 0,1, 0,1, 1,1, 0,1,
 0,1, 1,1, 0,1, 1,1,
 0,1, 1,1, 1,1, 1,1,
 1,1, 1,1, 1,1, 1,1,
 1,1, 1,2, 1,1, 1,2,
 1,2, 1,2, 1,2, 1,2,
 1,2, 2,2, 1,2, 2,2,
 2,2, 2,2, 2,2, 2,2,
 2,2, 2,4, 2,2, 2,4,
 2,4, 2,4, 2,4, 2,4,
 2,4, 4,4, 2,4, 4,4,
 4,4, 4,4, 4,4, 4,4,
 4,4, 4,8, 4,4, 4,8,
 4,8, 4,8, 4,8, 4,8,
 4,8, 8,8, 4,8, 8,8,
 8,8, 8,8, 8,8, 8,8,
 16,16,16,16,16,16,16,16,
 0,0, 0,0, 0,0, 0,0,
};

#define O(a) (a*RATE_STEPS)
static const UINT8 eg_rate_select[32+64+32]={
O(18),O(18),O(18),O(18),O(18),O(18),O(18),O(18),
O(18),O(18),O(18),O(18),O(18),O(18),O(18),O(18),
O(18),O(18),O(18),O(18),O(18),O(18),O(18),O(18),
O(18),O(18),O(18),O(18),O(18),O(18),O(18),O(18),
O(18),O(18),
            O( 2),O( 3),
O( 0),O( 1),O( 2),O( 3),
O( 0),O( 1),O( 2),O( 3),
O( 0),O( 1),O( 2),O( 3),
O( 0),O( 1),O( 2),O( 3),
O( 0),O( 1),O( 2),O( 3),
O( 0),O( 1),O( 2),O( 3),
O( 0),O( 1),O( 2),O( 3),
O( 0),O( 1),O( 2),O( 3),
O( 0),O( 1),O( 2),O( 3),
O( 0),O( 1),O( 2),O( 3),
O( 0),O( 1),O( 2),O( 3),
O( 4),O( 5),O( 6),O( 7),
O( 8),O( 9),O(10),O(11),
O(12),O(13),O(14),O(15),
O(16),O(16),O(16),O(16),
O(16),O(16),O(16),O(16),O(16),O(16),O(16),O(16),
O(16),O(16),O(16),O(16),O(16),O(16),O(16),O(16),
O(16),O(16),O(16),O(16),O(16),O(16),O(16),O(16),
O(16),O(16),O(16),O(16),O(16),O(16),O(16),O(16)
};

#undef O
#define O(a) (a*1)
static const UINT8 eg_rate_shift[32+64+32]={
O(11),O(11),O(11),O(11),O(11),O(11),O(11),O(11),
O(11),O(11),O(11),O(11),O(11),O(11),O(11),O(11),
O(11),O(11),O(11),O(11),O(11),O(11),O(11),O(11),
O(11),O(11),O(11),O(11),O(11),O(11),O(11),O(11),
O(11),O(11),O(11),O(11),
O(10),O(10),O(10),O(10),
O( 9),O( 9),O( 9),O( 9),
O( 8),O( 8),O( 8),O( 8),
O( 7),O( 7),O( 7),O( 7),
O( 6),O( 6),O( 6),O( 6),
O( 5),O( 5),O( 5),O( 5),
O( 4),O( 4),O( 4),O( 4),
O( 3),O( 3),O( 3),O( 3),
O( 2),O( 2),O( 2),O( 2),
O( 1),O( 1),O( 1),O( 1),
O( 0),O( 0),O( 0),O( 0),
O( 0),O( 0),O( 0),O( 0),
O( 0),O( 0),O( 0),O( 0),
O( 0),O( 0),O( 0),O( 0),
O( 0),O( 0),O( 0),O( 0),
O( 0),O( 0),O( 0),O( 0),O( 0),O( 0),O( 0),O( 0),
O( 0),O( 0),O( 0),O( 0),O( 0),O( 0),O( 0),O( 0),
O( 0),O( 0),O( 0),O( 0),O( 0),O( 0),O( 0),O( 0),
O( 0),O( 0),O( 0),O( 0),O( 0),O( 0),O( 0),O( 0)
};

#undef O
static const UINT8 dt_tab[4 * 32]={
	0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
	0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
	0, 0, 0, 0, 1, 1, 1, 1, 1, 1, 1, 1, 2, 2, 2, 2,
	2, 3, 3, 3, 4, 4, 4, 5, 5, 6, 6, 7, 8, 8, 8, 8,
	1, 1, 1, 1, 2, 2, 2, 2, 2, 3, 3, 3, 4, 4, 4, 5,
	5, 6, 6, 7, 8, 8, 9,10,11,12,13,14,16,16,16,16,
	2, 2, 2, 2, 2, 3, 3, 3, 4, 4, 4, 5, 5, 6, 6, 7,
	8 , 8, 9,10,11,12,13,14,16,17,19,20,22,22,22,22
};

static const UINT8 opn_fktable[16] = {0,0,0,0,0,0,0,1,2,3,3,3,3,3,3,3};

static const UINT32 lfo_samples_per_step[8] = {108, 77, 71, 67, 62, 44, 8, 5};

static const UINT8 lfo_ams_depth_shift[4] = {8, 3, 1, 0};

static const UINT8 lfo_pm_output[7*8][8]={
 {0,   0,   0,   0,   0,   0,   0,   0},
 {0,   0,   0,   0,   0,   0,   0,   0},
 {0,   0,   0,   0,   0,   0,   0,   0},
 {0,   0,   0,   0,   0,   0,   0,   0},
 {0,   0,   0,   0,   0,   0,   0,   0},
 {0,   0,   0,   0,   0,   0,   0,   0},
 {0,   0,   0,   0,   0,   0,   0,   0},
 {0,   0,   0,   0,   1,   1,   1,   1},
 {0,   0,   0,   0,   0,   0,   0,   0},
 {0,   0,   0,   0,   0,   0,   0,   0},
 {0,   0,   0,   0,   0,   0,   0,   0},
 {0,   0,   0,   0,   0,   0,   0,   0},
 {0,   0,   0,   0,   0,   0,   0,   0},
 {0,   0,   0,   0,   0,   0,   0,   0},
 {0,   0,   0,   0,   1,   1,   1,   1},
 {0,   0,   1,   1,   2,   2,   2,   3},
 {0,   0,   0,   0,   0,   0,   0,   0},
 {0,   0,   0,   0,   0,   0,   0,   0},
 {0,   0,   0,   0,   0,   0,   0,   0},
 {0,   0,   0,   0,   0,   0,   0,   0},
 {0,   0,   0,   0,   0,   0,   0,   1},
 {0,   0,   0,   0,   1,   1,   1,   1},
 {0,   0,   1,   1,   2,   2,   2,   3},
 {0,   0,   2,   3,   4,   4,   5,   6},
 {0,   0,   0,   0,   0,   0,   0,   0},
 {0,   0,   0,   0,   0,   0,   0,   0},
 {0,   0,   0,   0,   0,   0,   1,   1},
 {0,   0,   0,   0,   1,   1,   1,   1},
 {0,   0,   0,   1,   1,   1,   1,   2},
 {0,   0,   1,   1,   2,   2,   2,   3},
 {0,   0,   2,   3,   4,   4,   5,   6},
 {0,   0,   4,   6,   8,   8, 0xa, 0xc},
 {0,   0,   0,   0,   0,   0,   0,   0},
 {0,   0,   0,   0,   1,   1,   1,   1},
 {0,   0,   0,   1,   1,   1,   2,   2},
 {0,   0,   1,   1,   2,   2,   3,   3},
 {0,   0,   1,   2,   2,   2,   3,   4},
 {0,   0,   2,   3,   4,   4,   5,   6},
 {0,   0,   4,   6,   8,   8, 0xa, 0xc},
 {0,   0,   8, 0xc,0x10,0x10,0x14,0x18},
 {0,   0,   0,   0,   0,   0,   0,   0},
 {0,   0,   0,   0,   2,   2,   2,   2},
 {0,   0,   0,   2,   2,   2,   4,   4},
 {0,   0,   2,   2,   4,   4,   6,   6},
 {0,   0,   2,   4,   4,   4,   6,   8},
 {0,   0,   4,   6,   8,   8, 0xa, 0xc},
 {0,   0,   8, 0xc,0x10,0x10,0x14,0x18},
 {0,   0,0x10,0x18,0x20,0x20,0x28,0x30},
 {0,   0,   0,   0,   0,   0,   0,   0},
 {0,   0,   0,   0,   4,   4,   4,   4},
 {0,   0,   0,   4,   4,   4,   8,   8},
 {0,   0,   4,   4,   8,   8, 0xc, 0xc},
 {0,   0,   4,   8,   8,   8, 0xc,0x10},
 {0,   0,   8, 0xc,0x10,0x10,0x14,0x18},
 {0,   0,0x10,0x18,0x20,0x20,0x28,0x30},
 {0,   0,0x20,0x30,0x40,0x40,0x50,0x60},
};

static const int steps[49] =
{
	 16,  17,   19,   21,   23,   25,   28,
	 31,  34,   37,   41,   45,   50,   55,
	 60,  66,   73,   80,   88,   97,  107,
	118, 130,  143,  157,  173,  190,  209,
	230, 253,  279,  307,  337,  371,  408,
	449, 494,  544,  598,  658,  724,  796,
	876, 963, 1060, 1166, 1282, 1411, 1552
};
static const int step_inc[8] = { -1*16, -1*16, -1*16, -1*16, 2*16, 5*16, 7*16, 9*16 };

#define SC(db) (U32) ( db * (4.0/ENV_STEP) )
static const U32 sl_table[16]={
    SC( 0),SC( 1),SC( 2),SC(3 ),SC(4 ),SC(5 ),SC(6 ),SC( 7),
    SC( 8),SC( 9),SC(10),SC(11),SC(12),SC(13),SC(14),SC(31)
};
#undef SC

/* Tables, aligned by hand (AmigaOS does not promise 16-byte alignment of
 * static data). 32-bit entries so the 68060 needs no zero-extension. */
static U32 table_storage[TL_RES_LEN + SIN_LEN/2 + 4];
static U32 *tl_base;
static U32 *sin_mag;
static S32 lfo_pm_table[128*8*32];
static S16 jedi_table[49*16];
static U16 next_step[49*16];
static int tables_ready, tables_good;

/* ------------------------------------------------------------------ */

typedef struct {
    U32 phase;
    S32 Incr;
    U32 vol_out;
    U32 AMmask;
    S32 volume;
    U32 tl;
    U32 sl;
    U32 ar, d1r, d2r, rr, mul;
    const S32 *DT;
    U8 KSR, ksr, state, key, ssg, ssgn;
    U8 eg_sh_ar, eg_sel_ar, eg_sh_d1r, eg_sel_d1r, eg_sh_d2r, eg_sel_d2r, eg_sh_rr, eg_sel_rr;
    U8 pad[2];
} Slot;

typedef struct {
    Slot SLOT[4];          /* M1, M2, C1, C2 (SLOT1, SLOT3, SLOT2, SLOT4) */
    S32 op1_out[2];
    S32 mem_value;
    S32 pms;
    U32 fc;
    U32 block_fnum;
    U32 cmask;             /* AND of per-slot envelope tick masks */
    U32 inc[4];            /* constant phase steps for this block */
    U8 ALGO, FB, ams, kcode;
} Ch;

typedef struct {
    U8 flag, flagMask, now_data, IL;
    U32 now_addr, now_step, step, start, end;
    S32 adpcm_acc, adpcm_step, adpcm_out;
    S8 vol_mul;
    U8 vol_shift, pan;     /* pan: index into out_adpcm (0..3) */
} AChan;

struct Neo060 {
    Ch CH[6];
    /* ST */
    U32 clock, rate;
    double freqbase;
    int timer_prescaler;
    U8 address, irq, irqmask, status, fn_h, prescaler_sel;
    U32 mode;
    S32 TA, TAC, TBC, tac_step;
    U8 TB;
    S32 dt_tab[8][32];
    /* SL3 */
    U32 sl3_fc[3];
    U8 sl3_fn_h;
    U8 sl3_kcode[3];
    U32 sl3_block_fnum[3];
    U8 key_csm;
    /* OPN */
    U32 pan[12];
    U32 eg_cnt, eg_timer, eg_timer_add, eg_timer_overflow;
    U32 fn_table[4096];
    U32 fn_max;
    U8 lfo_cnt;
    U32 lfo_timer, lfo_timer_add, lfo_timer_overflow, LFO_AM, LFO_PM;
    INT32 out_delta[4];
    /* YM2610 */
    U8 REGS[512];
    U8 addr_A1;
    U8 *pcmbuf;
    U32 pcm_size;
    U8 adpcmTL;
    AChan adpcm[6];
    U32 adpcmreg[0x30];
    U8 adpcm_arrivedEndAddress;
    YM_DELTAT deltaT;
    DEV_LOGGER logger;
    /* SSG and mix (src/neo_core.c) */
    EPSG *ssg;
    U64 fmweight, ssgweight, divisor;
    unsigned mix_shift;
    /* block scratch */
    U16 egcum[N_BLOCK+1];
    U8 am_s[N_BLOCK];
    U8 pm_s[N_BLOCK];
    U16 lchg[N_BLOCK+1];
    unsigned nruns;
    U32 runinc[N_BLOCK][4];
    DEV_SMPL sl[N_BLOCK], sr[N_BLOCK];
};

/* ------------------------------------------------------------------ */
/* Tables: same formulas as init_tables() / Init_ADPCMATable().          */

static void init_tables(void)
{
    signed int i, x, n;
    double o, m;
    static S16 tl_tab[TL_TAB_LEN];
    static U16 sin_tab[SIN_LEN];
    if (tables_ready) return;
    tables_ready = 1;
    tl_base = (U32 *)(((uintptr_t)table_storage + 15) & ~(uintptr_t)15);
    sin_mag = tl_base + TL_RES_LEN;

    for (x = 0; x < TL_RES_LEN; x++)
    {
        m = (1<<16) / pow(2, (x+1) * (ENV_STEP/4.0) / 8.0);
        m = floor(m);
        n = (int)m;
        n >>= 4;
        if (n&1) n = (n>>1)+1; else n = n>>1;
        n <<= 2;
        tl_tab[ x*2 + 0 ] = n;
        tl_tab[ x*2 + 1 ] = -tl_tab[ x*2 + 0 ];
        for (i = 1; i < 13; i++)
        {
            tl_tab[ x*2+0 + i*2*TL_RES_LEN ] =  tl_tab[ x*2+0 ]>>i;
            tl_tab[ x*2+1 + i*2*TL_RES_LEN ] = -tl_tab[ x*2+0 + i*2*TL_RES_LEN ];
        }
    }
    for (i = 0; i < SIN_LEN; i++)
    {
        m = sin( ((i*2)+1) * M_PI / SIN_LEN );
        if (m > 0.0)
            o = 8*log(1.0/m)/log(2.0);
        else
            o = 8*log(-1.0/m)/log(2.0);
        o = o / (ENV_STEP/4);
        n = (int)(2.0*o);
        if (n&1) n = (n>>1)+1; else n = n>>1;
        sin_tab[ i ] = n*2 + (m>=0.0? 0: 1 );
    }
    for (x = 0; x < TL_RES_LEN; x++) tl_base[x] = (U16)tl_tab[x*2];
    for (i = 0; i < SIN_LEN/2; i++) sin_mag[i] = sin_tab[i]>>1;

    for (i = 0; i < 8; i++)
    {
        U8 fnum;
        for (fnum = 0; fnum < 128; fnum++)
        {
            U8 value, step;
            U32 offset_depth = i, offset_fnum_bit, bit_tmp;
            for (step = 0; step < 8; step++)
            {
                value = 0;
                for (bit_tmp = 0; bit_tmp < 7; bit_tmp++)
                    if (fnum & (1<<bit_tmp))
                    {
                        offset_fnum_bit = bit_tmp * 8;
                        value += lfo_pm_output[offset_fnum_bit + offset_depth][step];
                    }
                lfo_pm_table[(fnum*32*8) + (i*32) + step   + 0] = value;
                lfo_pm_table[(fnum*32*8) + (i*32) +(step^7)+ 8] = value;
                lfo_pm_table[(fnum*32*8) + (i*32) + step   +16] = -value;
                lfo_pm_table[(fnum*32*8) + (i*32) +(step^7)+24] = -value;
            }
        }
    }

    {
        int step, nib;
        for (step = 0; step < 49; step++)
            for (nib = 0; nib < 16; nib++)
            {
                int value = (2*(nib & 0x07) + 1) * steps[step] / 8;
                int next = step*16 + step_inc[nib&7];
                jedi_table[step*16 + nib] = (S16)((nib&0x08) ? -value : value);
                if (next < 0) next = 0;
                if (next > 48*16) next = 48*16;
                next_step[step*16 + nib] = (U16)next;
            }
    }

    /* The compact operator lookup must equal the 13-octave table it
     * replaces: sin_tab = magnitude*2 + sign, and each octave of tl_tab is
     * the first one shifted (the identities NEO_COMPACT relies on). */
    tables_good = 1;
    for (i = 0; i < SIN_LEN; i++)
        if (sin_tab[i] != (U16)(sin_mag[i & (SIN_LEN/2-1)]*2 + (i >= SIN_LEN/2)))
            tables_good = 0;
    for (x = 0; x < TL_RES_LEN; x++)
    {
        if (tl_base[x] >= 8192) tables_good = 0;
        for (i = 0; i < 13; i++)
        {
            if (tl_tab[x*2 + i*2*TL_RES_LEN] != (S16)(tl_base[x] >> i)) tables_good = 0;
            if (tl_tab[x*2+1 + i*2*TL_RES_LEN] != -(S16)(tl_base[x] >> i)) tables_good = 0;
        }
    }
    if ((uintptr_t)tl_base & 15) tables_good = 0;
}

int neo060_tables_ok(void) { init_tables(); return tables_good; }

/* ------------------------------------------------------------------ */
/* Envelope generator, key on/off, SSG-EG: same code as fmopn.c          */

N_INLINE U32 ssg_vol(const Slot *s)
{
    if ((s->ssg&0x08) && (s->ssgn ^ (s->ssg&0x04)))
        return ((U32)(0x200 - s->volume) & MAX_ATT_INDEX) + s->tl;
    return (U32)s->volume + s->tl;
}

static U32 slot_tick_mask(const Slot *s)
{
    switch (s->state)
    {
    case EG_ATT: return (1u<<s->eg_sh_ar)-1;
    case EG_DEC: return (1u<<s->eg_sh_d1r)-1;
    case EG_SUS: return (1u<<s->eg_sh_d2r)-1;
    case EG_REL: return (1u<<s->eg_sh_rr)-1;
    }
    return 0xffffffffu;
}

static void ch_refresh_mask(Ch *c)
{
    c->cmask = slot_tick_mask(&c->SLOT[0]) & slot_tick_mask(&c->SLOT[1])
             & slot_tick_mask(&c->SLOT[2]) & slot_tick_mask(&c->SLOT[3]);
}

N_INLINE void eg_slot(Slot *SLOT, U32 cnt)
{
    switch (SLOT->state)
    {
    case EG_ATT:
        if (!(cnt & ((1<<SLOT->eg_sh_ar)-1)))
        {
            SLOT->volume += (~SLOT->volume * (eg_inc[SLOT->eg_sel_ar + ((cnt>>SLOT->eg_sh_ar)&7)]))>>4;
            if (SLOT->volume <= MIN_ATT_INDEX)
            {
                SLOT->volume = MIN_ATT_INDEX;
                SLOT->state = (SLOT->sl == MIN_ATT_INDEX) ? EG_SUS : EG_DEC;
            }
            SLOT->vol_out = ssg_vol(SLOT);
        }
        break;
    case EG_DEC:
        if (!(cnt & ((1<<SLOT->eg_sh_d1r)-1)))
        {
            if (SLOT->ssg&0x08)
            {
                if (SLOT->volume < 0x200)
                {
                    SLOT->volume += 4 * eg_inc[SLOT->eg_sel_d1r + ((cnt>>SLOT->eg_sh_d1r)&7)];
                    if (SLOT->ssgn ^ (SLOT->ssg&0x04))
                        SLOT->vol_out = ((U32)(0x200 - SLOT->volume) & MAX_ATT_INDEX) + SLOT->tl;
                    else
                        SLOT->vol_out = (U32)SLOT->volume + SLOT->tl;
                }
            }
            else
            {
                SLOT->volume += eg_inc[SLOT->eg_sel_d1r + ((cnt>>SLOT->eg_sh_d1r)&7)];
                SLOT->vol_out = (U32)SLOT->volume + SLOT->tl;
            }
            if (SLOT->volume >= (S32)(SLOT->sl))
                SLOT->state = EG_SUS;
        }
        break;
    case EG_SUS:
        if (!(cnt & ((1<<SLOT->eg_sh_d2r)-1)))
        {
            if (SLOT->ssg&0x08)
            {
                if (SLOT->volume < 0x200)
                {
                    SLOT->volume += 4 * eg_inc[SLOT->eg_sel_d2r + ((cnt>>SLOT->eg_sh_d2r)&7)];
                    if (SLOT->ssgn ^ (SLOT->ssg&0x04))
                        SLOT->vol_out = ((U32)(0x200 - SLOT->volume) & MAX_ATT_INDEX) + SLOT->tl;
                    else
                        SLOT->vol_out = (U32)SLOT->volume + SLOT->tl;
                }
            }
            else
            {
                SLOT->volume += eg_inc[SLOT->eg_sel_d2r + ((cnt>>SLOT->eg_sh_d2r)&7)];
                if (SLOT->volume >= MAX_ATT_INDEX)
                    SLOT->volume = MAX_ATT_INDEX;
                SLOT->vol_out = (U32)SLOT->volume + SLOT->tl;
            }
        }
        break;
    case EG_REL:
        if (!(cnt & ((1<<SLOT->eg_sh_rr)-1)))
        {
            if (SLOT->ssg&0x08)
            {
                if (SLOT->volume < 0x200)
                    SLOT->volume += 4 * eg_inc[SLOT->eg_sel_rr + ((cnt>>SLOT->eg_sh_rr)&7)];
                if (SLOT->volume >= 0x200)
                {
                    SLOT->volume = MAX_ATT_INDEX;
                    SLOT->state = EG_OFF;
                }
            }
            else
            {
                SLOT->volume += eg_inc[SLOT->eg_sel_rr + ((cnt>>SLOT->eg_sh_rr)&7)];
                if (SLOT->volume >= MAX_ATT_INDEX)
                {
                    SLOT->volume = MAX_ATT_INDEX;
                    SLOT->state = EG_OFF;
                }
            }
            SLOT->vol_out = (U32)SLOT->volume + SLOT->tl;
        }
        break;
    }
}

N_NOINLINE void eg_chan(Ch *c, U32 cnt)
{
    eg_slot(&c->SLOT[0], cnt);
    eg_slot(&c->SLOT[1], cnt);
    eg_slot(&c->SLOT[2], cnt);
    eg_slot(&c->SLOT[3], cnt);
    ch_refresh_mask(c);
}

static void ssg_eg_chan(Ch *c)
{
    unsigned i;
    for (i = 0; i < 4; i++)
    {
        Slot *SLOT = &c->SLOT[i];
        if ((SLOT->ssg & 0x08) && (SLOT->volume >= 0x200) && (SLOT->state > EG_REL))
        {
            if (SLOT->ssg & 0x01)
            {
                if (SLOT->ssg & 0x02)
                    SLOT->ssgn = 4;
                if ((SLOT->state != EG_ATT) && !(SLOT->ssgn ^ (SLOT->ssg & 0x04)))
                    SLOT->volume = MAX_ATT_INDEX;
            }
            else
            {
                if (SLOT->ssg & 0x02)
                    SLOT->ssgn ^= 4;
                else
                    SLOT->phase = 0;
                if (SLOT->state != EG_ATT)
                {
                    if ((SLOT->ar + SLOT->ksr) < 94)
                        SLOT->state = (SLOT->volume <= MIN_ATT_INDEX) ? ((SLOT->sl == MIN_ATT_INDEX) ? EG_SUS : EG_DEC) : EG_ATT;
                    else
                    {
                        SLOT->volume = MIN_ATT_INDEX;
                        SLOT->state = (SLOT->sl == MIN_ATT_INDEX) ? EG_SUS : EG_DEC;
                    }
                }
            }
            if (SLOT->ssgn ^ (SLOT->ssg&0x04))
                SLOT->vol_out = ((U32)(0x200 - SLOT->volume) & MAX_ATT_INDEX) + SLOT->tl;
            else
                SLOT->vol_out = (U32)SLOT->volume + SLOT->tl;
        }
    }
}

static void keyon_body(Slot *SLOT)
{
    SLOT->phase = 0;
    SLOT->ssgn = 0;
    if ((SLOT->ar + SLOT->ksr) < 94)
        SLOT->state = (SLOT->volume <= MIN_ATT_INDEX) ? ((SLOT->sl == MIN_ATT_INDEX) ? EG_SUS : EG_DEC) : EG_ATT;
    else
    {
        SLOT->volume = MIN_ATT_INDEX;
        SLOT->state = (SLOT->sl == MIN_ATT_INDEX) ? EG_SUS : EG_DEC;
    }
    if ((SLOT->ssg&0x08) && (SLOT->ssgn ^ (SLOT->ssg&0x04)))
        SLOT->vol_out = ((U32)(0x200 - SLOT->volume) & MAX_ATT_INDEX) + SLOT->tl;
    else
        SLOT->vol_out = (U32)SLOT->volume + SLOT->tl;
}

static void keyoff_body(Slot *SLOT)
{
    if (SLOT->state > EG_REL)
    {
        SLOT->state = EG_REL;
        if (SLOT->ssg&0x08)
        {
            if (SLOT->ssgn ^ (SLOT->ssg&0x04))
                SLOT->volume = (0x200 - SLOT->volume) & MAX_ATT_INDEX;
            if (SLOT->volume >= 0x200)
            {
                SLOT->volume = MAX_ATT_INDEX;
                SLOT->state  = EG_OFF;
            }
            SLOT->vol_out = (U32)SLOT->volume + SLOT->tl;
        }
    }
}

static void FM_KEYON(struct Neo060 *N, Ch *CH, int s)
{
    Slot *SLOT = &CH->SLOT[s];
    if (!SLOT->key && (!N->key_csm || CH != &N->CH[2]))
        keyon_body(SLOT);
    SLOT->key = 1;
}

static void FM_KEYOFF(struct Neo060 *N, Ch *CH, int s)
{
    Slot *SLOT = &CH->SLOT[s];
    if (SLOT->key && (!N->key_csm || CH != &N->CH[2]))
        keyoff_body(SLOT);   /* LegacyMode is never set for this chip */
    SLOT->key = 0;
}

static void FM_KEYON_CSM(struct Neo060 *N, Ch *CH, int s)
{
    Slot *SLOT = &CH->SLOT[s];
    if (!SLOT->key && !N->key_csm)
        keyon_body(SLOT);
}

static void FM_KEYOFF_CSM(Ch *CH, int s)
{
    Slot *SLOT = &CH->SLOT[s];
    if (!SLOT->key)
        keyoff_body(SLOT);
}

static void CSMKeyControl(struct Neo060 *N, Ch *CH)
{
    FM_KEYON_CSM(N, CH, SLOT1);
    FM_KEYON_CSM(N, CH, SLOT2);
    FM_KEYON_CSM(N, CH, SLOT3);
    FM_KEYON_CSM(N, CH, SLOT4);
    N->key_csm = 1;
    ch_refresh_mask(CH);
}

/* ------------------------------------------------------------------ */
/* Frequencies                                                          */

static void refresh_fc_eg_slot(struct Neo060 *N, Slot *SLOT, int fc, int kc)
{
    fc += SLOT->DT[kc];
    if (fc < 0) fc += N->fn_max;
    SLOT->Incr = (fc * SLOT->mul) >> 1;
    kc = kc >> SLOT->KSR;
    if (SLOT->ksr != kc)
    {
        SLOT->ksr = kc;
        if ((SLOT->ar + SLOT->ksr) < (32+62))
        {
            SLOT->eg_sh_ar  = eg_rate_shift [SLOT->ar  + SLOT->ksr ];
            SLOT->eg_sel_ar = eg_rate_select[SLOT->ar  + SLOT->ksr ];
        }
        else
        {
            SLOT->eg_sh_ar  = 0;
            SLOT->eg_sel_ar = 18*RATE_STEPS;
        }
        SLOT->eg_sh_d1r = eg_rate_shift [SLOT->d1r + SLOT->ksr];
        SLOT->eg_sel_d1r= eg_rate_select[SLOT->d1r + SLOT->ksr];
        SLOT->eg_sh_d2r = eg_rate_shift [SLOT->d2r + SLOT->ksr];
        SLOT->eg_sel_d2r= eg_rate_select[SLOT->d2r + SLOT->ksr];
        SLOT->eg_sh_rr  = eg_rate_shift [SLOT->rr  + SLOT->ksr];
        SLOT->eg_sel_rr = eg_rate_select[SLOT->rr  + SLOT->ksr];
    }
}

static void refresh_fc_eg_chan(struct Neo060 *N, Ch *CH)
{
    if (CH->SLOT[SLOT1].Incr == -1)
    {
        int fc = CH->fc;
        int kc = CH->kcode;
        refresh_fc_eg_slot(N, &CH->SLOT[SLOT1], fc, kc);
        refresh_fc_eg_slot(N, &CH->SLOT[SLOT2], fc, kc);
        refresh_fc_eg_slot(N, &CH->SLOT[SLOT3], fc, kc);
        refresh_fc_eg_slot(N, &CH->SLOT[SLOT4], fc, kc);
        ch_refresh_mask(CH);
    }
}

static void refresh_ch2(struct Neo060 *N)
{
    Ch *c = &N->CH[2];
    if (N->mode & 0xc0)
    {
        if (c->SLOT[SLOT1].Incr == -1)
        {
            refresh_fc_eg_slot(N, &c->SLOT[SLOT1], N->sl3_fc[1], N->sl3_kcode[1]);
            refresh_fc_eg_slot(N, &c->SLOT[SLOT2], N->sl3_fc[2], N->sl3_kcode[2]);
            refresh_fc_eg_slot(N, &c->SLOT[SLOT3], N->sl3_fc[0], N->sl3_kcode[0]);
            refresh_fc_eg_slot(N, &c->SLOT[SLOT4], c->fc, c->kcode);
            ch_refresh_mask(c);
        }
    }
    else
        refresh_fc_eg_chan(N, c);
}

/* ym2610_update_req(): an update of length 0 before most register writes */
static void update0(struct Neo060 *N)
{
    int i;
    refresh_fc_eg_chan(N, &N->CH[0]);
    refresh_fc_eg_chan(N, &N->CH[1]);
    refresh_ch2(N);
    refresh_fc_eg_chan(N, &N->CH[3]);
    refresh_fc_eg_chan(N, &N->CH[4]);
    refresh_fc_eg_chan(N, &N->CH[5]);
    for (i = 0; i < 6; i++)
    {
        ssg_eg_chan(&N->CH[i]);
        ch_refresh_mask(&N->CH[i]);
    }
}

/* ------------------------------------------------------------------ */
/* Timers                                                               */

static void FM_STATUS_SET(struct Neo060 *N, int flag)
{
    N->status |= flag;
    if (!N->irq && (N->status & N->irqmask)) N->irq = 1;
}

static void FM_STATUS_RESET(struct Neo060 *N, int flag)
{
    N->status &= ~flag;
    if (N->irq && !(N->status & N->irqmask)) N->irq = 0;
}

static void TimerAOver(struct Neo060 *N)
{
    if (N->mode & 0x04) FM_STATUS_SET(N, 0x01);
    N->TAC = (1024-N->TA);
    N->TAC *= 4096;
}

static void TimerBOver(struct Neo060 *N)
{
    if (N->mode & 0x08) FM_STATUS_SET(N, 0x02);
    N->TBC = (256-N->TB)<<4;
    N->TBC *= 4096;
}

static void set_timers(struct Neo060 *N, int v)
{
    if ((N->mode ^ v) & 0xC0)
    {
        N->CH[2].SLOT[SLOT1].Incr = -1;
        if (((v & 0xC0) != 0x80) && N->key_csm)
        {
            FM_KEYOFF_CSM(&N->CH[2], SLOT1);
            FM_KEYOFF_CSM(&N->CH[2], SLOT2);
            FM_KEYOFF_CSM(&N->CH[2], SLOT3);
            FM_KEYOFF_CSM(&N->CH[2], SLOT4);
            N->key_csm = 0;
            ch_refresh_mask(&N->CH[2]);
        }
    }
    if ((v&1) && !(N->mode&1))
    {
        N->TAC = (1024-N->TA);
        N->TAC *= 4096;
    }
    else if (!(v & 1))
    {
        if (N->TAC != 0) N->TAC = 0;
    }
    if ((v&2) && !(N->mode&2))
    {
        N->TBC = (256-N->TB)<<4;
        N->TBC *= 4096;
    }
    else if (!(v & 2))
    {
        if (N->TBC != 0) N->TBC = 0;
    }
    N->status &= (~v >> 4);
    if (N->irq && !(N->status & N->irqmask)) N->irq = 0;
    N->mode = v;
}

/* ------------------------------------------------------------------ */
/* Registers: same effects as OPNWriteMode / OPNWriteReg / FM_ADPCMAWrite */

static void OPNWriteMode(struct Neo060 *N, int r, int v)
{
    U8 c;
    Ch *CH;
    switch (r)
    {
    case 0x22:
        if (v&8)
            N->lfo_timer_overflow = lfo_samples_per_step[v&7] << LFO_SH;
        else
        {
            N->lfo_timer_overflow = 0;
            N->lfo_timer = 0;
            N->lfo_cnt   = 0;
            N->LFO_PM    = 0;
            N->LFO_AM    = 126;
        }
        break;
    case 0x24: N->TA = (N->TA & 0x03)|(((int)v)<<2); break;
    case 0x25: N->TA = (N->TA & 0x3fc)|(v&3); break;
    case 0x26: N->TB = (U8)v; break;
    case 0x27: set_timers(N, v); break;
    case 0x28:
        c = v & 0x03;
        if (c == 3) break;
        if (v&0x04) c += 3;
        CH = &N->CH[c];
        if (v&0x10) FM_KEYON(N,CH,SLOT1); else FM_KEYOFF(N,CH,SLOT1);
        if (v&0x20) FM_KEYON(N,CH,SLOT2); else FM_KEYOFF(N,CH,SLOT2);
        if (v&0x40) FM_KEYON(N,CH,SLOT3); else FM_KEYOFF(N,CH,SLOT3);
        if (v&0x80) FM_KEYON(N,CH,SLOT4); else FM_KEYOFF(N,CH,SLOT4);
        ch_refresh_mask(CH);
        break;
    }
}

static void OPNWriteReg(struct Neo060 *N, int r, int v)
{
    Ch *CH;
    Slot *SLOT;
    U8 c = r & 3;
    if (c == 3) return;
    if (r >= 0x100) c += 3;
    CH = &N->CH[c];
    SLOT = &CH->SLOT[(r>>2)&3];

    switch (r & 0xf0)
    {
    case 0x30:
        SLOT->mul = (v&0x0f) ? (v&0x0f)*2 : 1;
        SLOT->DT  = N->dt_tab[(v>>4)&7];
        CH->SLOT[SLOT1].Incr = -1;
        break;
    case 0x40:
        SLOT->tl = (v&0x7f)<<(ENV_BITS-7);
        if ((SLOT->ssg&0x08) && (SLOT->ssgn ^ (SLOT->ssg&0x04)) && (SLOT->state > EG_REL))
            SLOT->vol_out = ((U32)(0x200 - SLOT->volume) & MAX_ATT_INDEX) + SLOT->tl;
        else
            SLOT->vol_out = (U32)SLOT->volume + SLOT->tl;
        break;
    case 0x50:
    {
        U8 old_KSR = SLOT->KSR;
        SLOT->ar = (v&0x1f) ? 32 + ((v&0x1f)<<1) : 0;
        SLOT->KSR = 3-(v>>6);
        if (SLOT->KSR != old_KSR)
            CH->SLOT[SLOT1].Incr = -1;
        if ((SLOT->ar + SLOT->ksr) < (32+62))
        {
            SLOT->eg_sh_ar  = eg_rate_shift [SLOT->ar  + SLOT->ksr ];
            SLOT->eg_sel_ar = eg_rate_select[SLOT->ar  + SLOT->ksr ];
        }
        else
        {
            SLOT->eg_sh_ar  = 0;
            SLOT->eg_sel_ar = 18*RATE_STEPS;
        }
        break;
    }
    case 0x60:
        SLOT->d1r = (v&0x1f) ? 32 + ((v&0x1f)<<1) : 0;
        SLOT->eg_sh_d1r = eg_rate_shift [SLOT->d1r + SLOT->ksr];
        SLOT->eg_sel_d1r= eg_rate_select[SLOT->d1r + SLOT->ksr];
        SLOT->AMmask = (v&0x80) ? ~0u : 0;
        break;
    case 0x70:
        SLOT->d2r = (v&0x1f) ? 32 + ((v&0x1f)<<1) : 0;
        SLOT->eg_sh_d2r = eg_rate_shift [SLOT->d2r + SLOT->ksr];
        SLOT->eg_sel_d2r= eg_rate_select[SLOT->d2r + SLOT->ksr];
        break;
    case 0x80:
        SLOT->sl = sl_table[ v>>4 ];
        if ((SLOT->state == EG_DEC) && (SLOT->volume >= (S32)(SLOT->sl)))
            SLOT->state = EG_SUS;
        SLOT->rr  = 34 + ((v&0x0f)<<2);
        SLOT->eg_sh_rr  = eg_rate_shift [SLOT->rr  + SLOT->ksr];
        SLOT->eg_sel_rr = eg_rate_select[SLOT->rr  + SLOT->ksr];
        break;
    case 0x90:
        SLOT->ssg = v&0x0f;
        if (SLOT->state > EG_REL)
        {
            if ((SLOT->ssg&0x08) && (SLOT->ssgn ^ (SLOT->ssg&0x04)))
                SLOT->vol_out = ((U32)(0x200 - SLOT->volume) & MAX_ATT_INDEX) + SLOT->tl;
            else
                SLOT->vol_out = (U32)SLOT->volume + SLOT->tl;
        }
        break;
    case 0xa0:
        switch ((r>>2)&3)
        {
        case 0:
        {
            U32 fn = (((U32)((N->fn_h)&7))<<8) + v;
            U8 blk = N->fn_h>>3;
            CH->kcode = (blk<<2) | opn_fktable[fn >> 7];
            CH->fc = N->fn_table[fn*2]>>(7-blk);
            CH->block_fnum = (blk<<11) | fn;
            CH->SLOT[SLOT1].Incr = -1;
            break;
        }
        case 1:
            N->fn_h = v&0x3f;
            break;
        case 2:
            if (r < 0x100)
            {
                U32 fn = (((U32)(N->sl3_fn_h&7))<<8) + v;
                U8 blk = N->sl3_fn_h>>3;
                N->sl3_kcode[c] = (blk<<2) | opn_fktable[fn >> 7];
                N->sl3_fc[c] = N->fn_table[fn*2]>>(7-blk);
                N->sl3_block_fnum[c] = (blk<<11) | fn;
                N->CH[2].SLOT[SLOT1].Incr = -1;
            }
            break;
        case 3:
            if (r < 0x100)
                N->sl3_fn_h = v&0x3f;
            break;
        }
        break;
    case 0xb0:
        switch ((r>>2)&3)
        {
        case 0:
            CH->ALGO = v&7;
            CH->FB   = SIN_BITS - ((v>>3)&7);
            break;
        case 1:
            CH->pms = (v & 7) * 32;
            CH->ams = lfo_ams_depth_shift[(v>>4) & 0x03];
            N->pan[ c*2   ] = (v & 0x80) ? ~0u : 0;
            N->pan[ c*2+1 ] = (v & 0x40) ? ~0u : 0;
            break;
        }
        break;
    }
    ch_refresh_mask(CH);
}

static void adpcm_volume(AChan *a, U8 tl)
{
    int volume = tl + a->IL;
    if (volume >= 63)
    {
        a->vol_mul   = 0;
        a->vol_shift = 0;
    }
    else
    {
        a->vol_mul   = 15 - (volume & 7);
        a->vol_shift =  1 + (volume >> 3);
    }
    a->adpcm_out = ((a->adpcm_acc * a->vol_mul) >> a->vol_shift) & ~3;
}

static void FM_ADPCMAWrite(struct Neo060 *N, int r, int v)
{
    AChan *adpcm = N->adpcm;
    U8 c = r&0x07;
    N->adpcmreg[r] = v&0xff;
    switch (r)
    {
    case 0x00:
        if (!(v&0x80))
        {
            for (c = 0; c < 6; c++)
                if ((v>>c)&1)
                {
                    adpcm[c].now_addr  = adpcm[c].start<<1;
                    adpcm[c].now_step  = 0;
                    adpcm[c].adpcm_acc = 0;
                    adpcm[c].adpcm_step= 0;
                    adpcm[c].adpcm_out = 0;
                    adpcm[c].flag      = 1;
                    if (N->pcmbuf == NULL)
                        adpcm[c].flag = 0;
                    else if (adpcm[c].start >= N->pcm_size)
                        adpcm[c].flag = 0;
                }
        }
        else
        {
            for (c = 0; c < 6; c++)
                if ((v>>c)&1)
                    adpcm[c].flag = 0;
        }
        break;
    case 0x01:
        N->adpcmTL = (v & 0x3f) ^ 0x3f;
        for (c = 0; c < 6; c++)
            adpcm_volume(&adpcm[c], N->adpcmTL);
        break;
    default:
        c = r&0x07;
        if (c >= 0x06) return;
        switch (r&0x38)
        {
        case 0x08:
            adpcm[c].IL = (v & 0x1f) ^ 0x1f;
            adpcm[c].pan = (U8)((v>>6)&0x03);
            adpcm_volume(&adpcm[c], N->adpcmTL);
            break;
        case 0x10:
        case 0x18:
            adpcm[c].start = ((N->adpcmreg[0x18 + c]*0x0100 | N->adpcmreg[0x10 + c]) << ADPCMA_ADDRESS_SHIFT);
            break;
        case 0x20:
        case 0x28:
            adpcm[c].end  = ((N->adpcmreg[0x28 + c]*0x0100 | N->adpcmreg[0x20 + c]) << ADPCMA_ADDRESS_SHIFT);
            adpcm[c].end += (1<<ADPCMA_ADDRESS_SHIFT) - 1;
            break;
        }
    }
}

static void deltat_status_set(void *chip, U8 changebits)
{
    ((struct Neo060 *)chip)->adpcm_arrivedEndAddress |= changebits;
}

static void deltat_status_reset(void *chip, U8 changebits)
{
    ((struct Neo060 *)chip)->adpcm_arrivedEndAddress &= (~changebits);
}

/* ym2610_write() */
static void ym_write(struct Neo060 *N, U8 a, U8 v)
{
    int addr, ch;
    switch (a&3)
    {
    case 0:
        N->address = v;
        N->addr_A1 = 0;
        if (v < 16) EPSG_writeIO(N->ssg, a, v);
        break;
    case 1:
        if (N->addr_A1 != 0) break;
        addr = N->address;
        N->REGS[addr] = v;
        switch (addr & 0xf0)
        {
        case 0x00:
            EPSG_writeIO(N->ssg, a, v);
            break;
        case 0x10:
            update0(N);
            switch (addr)
            {
            case 0x10: case 0x11: case 0x12: case 0x13: case 0x14:
            case 0x15: case 0x19: case 0x1a: case 0x1b:
                YM_DELTAT_ADPCM_Write(&N->deltaT, addr-0x10, v);
                break;
            case 0x1c:
            {
                U8 statusmask = ~v;
                for (ch = 0; ch < 6; ch++)
                    N->adpcm[ch].flagMask = statusmask&(1<<ch);
                N->deltaT.status_change_EOS_bit = statusmask & 0x80;
                N->adpcm_arrivedEndAddress &= statusmask;
                break;
            }
            }
            break;
        case 0x20:
            update0(N);
            OPNWriteMode(N, addr, v);
            break;
        default:
            update0(N);
            OPNWriteReg(N, addr, v);
        }
        break;
    case 2:
        N->address = v;
        N->addr_A1 = 1;
        break;
    case 3:
        if (N->addr_A1 != 1) break;
        update0(N);
        addr = N->address;
        N->REGS[addr | 0x100] = v;
        if (addr < 0x30)
            FM_ADPCMAWrite(N, addr, v);
        else
            OPNWriteReg(N, addr | 0x100, v);
    }
}

void neo060_write(struct Neo060 *N, unsigned port, unsigned reg, unsigned data)
{
    ym_write(N, (U8)(port*2), (U8)reg);
    ym_write(N, (U8)(port*2+1), (U8)data);
}

/* ------------------------------------------------------------------ */
/* Clock set-up: OPNSetPres / OPNPrescaler_w / init_timetables           */

static void init_timetables(struct Neo060 *N)
{
    int i, d;
    double rate;
    for (d = 0; d <= 3; d++)
        for (i = 0; i <= 31; i++)
        {
            rate = ((double)dt_tab[d*32 + i]) * N->freqbase * (1<<(FREQ_SH-10));
            N->dt_tab[d][i]   = (S32) rate;
            N->dt_tab[d+4][i] = -N->dt_tab[d][i];
        }
    for (i = 0; i < 4096; i++)
        N->fn_table[i] = (U32)( (double)i * 32 * N->freqbase * (1<<(FREQ_SH-10)) );
    N->fn_max = (U32)( (double)0x20000 * N->freqbase * (1<<(FREQ_SH-10)) );
}

static void OPNSetPres(struct Neo060 *N, int pres, int timer_prescaler, int SSGpres)
{
    N->freqbase = (N->rate) ? ((double)N->clock / N->rate) / pres : 0;
    if (fabs(N->freqbase - 1.0) < 0.00005)
        N->freqbase = 1.0;
    N->eg_timer_add  = (U32)((1<<EG_SH) * N->freqbase);
    N->eg_timer_overflow = ( 3 ) * (1<<EG_SH);
    N->lfo_timer_add  = (U32)((1<<LFO_SH) * N->freqbase);
    N->timer_prescaler = timer_prescaler;
    /* INTERNAL_TIMER_A evaluates this double expression per sample */
    N->tac_step = (int)(N->freqbase*4096);
    if (SSGpres) EPSG_set_clock(N->ssg, N->clock * 2 / SSGpres);
    init_timetables(N);
}

static void OPNPrescaler_w(struct Neo060 *N, int addr, int pre_divider)
{
    static const int opn_pres[4] = { 2*12 , 2*12 , 6*12 , 3*12 };
    static const int ssg_pres[4] = { 1    ,    1 ,    4 ,    2 };
    int sel;
    switch (addr)
    {
    case 0:    N->prescaler_sel = 2; break;
    case 1:    break;
    case 0x2d: N->prescaler_sel |= 0x02; break;
    case 0x2e: N->prescaler_sel |= 0x01; break;
    case 0x2f: N->prescaler_sel = 0; break;
    }
    sel = N->prescaler_sel & 3;
    OPNSetPres(N, opn_pres[sel]*pre_divider, opn_pres[sel]*pre_divider, ssg_pres[sel]*pre_divider);
}

/* ------------------------------------------------------------------ */
/* Life cycle: neo_core_open / ym2610_init / ym2610_reset_chip           */

static unsigned padded(unsigned n) { unsigned p = 1; while (p < n) p <<= 1; return p; }

static void reset_chip(struct Neo060 *N)
{
    int i, c, s;
    OPNPrescaler_w(N, 0, 2);
    EPSG_reset(N->ssg);
    N->irqmask = 0x03;
    FM_STATUS_SET(N, 0);
    FM_STATUS_RESET(N, 0);
    N->eg_timer = 0;
    N->eg_cnt   = 0;
    N->TAC = 0;
    N->TBC = 0;
    N->key_csm = 0;
    N->status = 0;
    N->mode = 0;
    N->irq = 0;
    memset(N->REGS, 0x00, sizeof(N->REGS));

    /* reset_channels() */
    N->mode = 0;
    for (c = 0; c < 6; c++)
    {
        Ch *ch = &N->CH[c];
        ch->mem_value = 0;
        ch->op1_out[0] = 0;
        ch->op1_out[1] = 0;
        ch->fc = 0;
        for (s = 0; s < 4; s++)
        {
            Slot *sl = &ch->SLOT[s];
            sl->DT = N->dt_tab[0];
            sl->Incr = -1;
            sl->key = 0;
            sl->phase = 0;
            sl->ssg = 0;
            sl->ssgn = 0;
            sl->state = EG_OFF;
            sl->volume = MAX_ATT_INDEX;
            sl->vol_out = MAX_ATT_INDEX;
        }
    }
    for (i = 0xb6; i >= 0xb4; i--)
    {
        OPNWriteReg(N, i, 0xc0);
        OPNWriteReg(N, i|0x100, 0xc0);
    }
    for (i = 0xb2; i >= 0x30; i--)
    {
        OPNWriteReg(N, i, 0);
        OPNWriteReg(N, i|0x100, 0);
    }
    OPNWriteMode(N, 0x27, 0x30);
    for (i = 0x26; i >= 0x20; i--) OPNWriteReg(N, i, 0);

    for (i = 0; i < 6; i++)
    {
        N->adpcm[i].step      = (U32)((float)(1<<ADPCM_SHIFT)*((float)N->freqbase)/3.0);
        N->adpcm[i].now_addr  = 0;
        N->adpcm[i].now_step  = 0;
        N->adpcm[i].start     = 0;
        N->adpcm[i].end       = 0;
        N->adpcm[i].vol_mul   = 0;
        N->adpcm[i].pan       = OUTD_CENTER;
        N->adpcm[i].flagMask  = 1<<i;
        N->adpcm[i].flag      = 0;
        N->adpcm[i].adpcm_acc = 0;
        N->adpcm[i].adpcm_step= 0;
        N->adpcm[i].adpcm_out = 0;
    }
    N->adpcmTL = 0x3f;
    N->adpcm_arrivedEndAddress = 0;
    N->deltaT.freqbase = N->freqbase;
    YM_DELTAT_ADPCM_Reset(&N->deltaT, OUTD_CENTER);
    for (c = 0; c < 6; c++) ch_refresh_mask(&N->CH[c]);
}

void neo060_reset(struct Neo060 *N)
{
    reset_chip(N);
    if (N->pcmbuf) memset(N->pcmbuf, 255, N->pcm_size);
    if (N->deltaT.memory) memset(N->deltaT.memory, 255, N->deltaT.memory_size);
}

void neo060_close(struct Neo060 *N)
{
    if (!N) return;
    if (N->ssg) EPSG_delete(N->ssg);
    free(N->pcmbuf);
    free(N->deltaT.memory);
    free(((unsigned char **)N)[-1]);
}

struct Neo060 *neo060_open(unsigned clock, unsigned rate, unsigned a, unsigned b)
{
    struct Neo060 *N;
    unsigned char *raw;
    init_tables();
    raw = (unsigned char *)calloc(1, sizeof(struct Neo060) + 16 + sizeof(void *));
    if (!raw) return NULL;
    N = (struct Neo060 *)(((uintptr_t)raw + sizeof(void *) + 15) & ~(uintptr_t)15);
    ((unsigned char **)N)[-1] = raw;

    /* neo_core_open(): SSG first, then the YM2610 */
    N->ssg = EPSG_new(clock/4, rate);
    if (!N->ssg) { neo060_close(N); return NULL; }
    /* ym2610_init() */
    N->clock = clock;
    N->rate = rate;
    N->deltaT.logger = &N->logger;
    N->deltaT.memory = NULL;
    N->deltaT.memory_size = 0;
    N->deltaT.memory_mask = 0;
    N->deltaT.status_set_handler = deltat_status_set;
    N->deltaT.status_reset_handler = deltat_status_reset;
    N->deltaT.status_change_which_chip = N;
    N->deltaT.status_change_EOS_bit = 0x80;
    YM_DELTAT_ADPCM_Init(&N->deltaT, YM_DELTAT_EMULATION_MODE_YM2610, 8, N->out_delta, 1<<23);
    /* back in neo_core_open() */
    EPSG_setVolumeMode(N->ssg, 1);
    EPSG_setFlags(N->ssg, YM2149_PIN26_HIGH);
    OPNPrescaler_w(N, 1, 2);          /* ym2610_link_ssg() */
    if (a)
    {
        unsigned n = padded(a);
        N->pcmbuf = (U8 *)malloc(n);
        if (!N->pcmbuf) { neo060_close(N); return NULL; }
        N->pcm_size = n;
    }
    if (b)
    {
        unsigned n = padded(b);
        N->deltaT.memory = (U8 *)malloc(n);
        if (!N->deltaT.memory) { neo060_close(N); return NULL; }
        N->deltaT.memory_size = n;
        YM_DELTAT_calc_mem_mask(&N->deltaT);
    }
    neo060_gain(N, 128, 128, 65536);
    neo060_reset(N);
    return N;
}

void neo060_rom(struct Neo060 *N, unsigned bank, unsigned offset, unsigned length, const unsigned char *data)
{
    if (bank)
    {
        if (offset > N->deltaT.memory_size) return;
        if (offset + length > N->deltaT.memory_size) length = N->deltaT.memory_size - offset;
        memcpy(N->deltaT.memory + offset, data, length);
    }
    else
    {
        if (offset > N->pcm_size) return;
        if (offset + length > N->pcm_size) length = N->pcm_size - offset;
        memcpy(N->pcmbuf + offset, data, length);
    }
}

static U64 gcd64(U64 a, U64 b) { while (b) { U64 t = a % b; a = b; b = t; } return a; }

void neo060_gain(struct Neo060 *N, unsigned fm, unsigned ssg, unsigned gain)
{
    U64 a = (U64)fm*gain, b = (U64)ssg*gain, den = (U64)256*65536, g = gcd64(gcd64(a, b), den), d;
    N->fmweight = a/g;
    N->ssgweight = b/g;
    N->divisor = den/g;
    d = N->divisor;
    N->mix_shift = 0;
    while (d > 1) { d >>= 1; N->mix_shift++; }
}

/* ------------------------------------------------------------------ */
/* Operator output (neo_op_lookup with the attenuation times 4)          */

N_INLINE S32 op_out(U32 idx, U32 e4)
{
    U32 q = e4 + sin_mag[idx & (SIN_LEN/2-1)];
    S32 v = (S32)(tl_base[q & (TL_RES_LEN-1)] >> (q>>8));
    return (idx & (SIN_LEN/2)) ? -v : v;
}

/* op_calc(): phase>>16 plus pm>>1 gives the same low 10 bits as
 * ((phase & ~0xffff) + (pm<<15)) >> 16. Without AM the attenuation is
 * clamped to QUIET4, where op_out() is exactly 0; with AM it is tested. */
#define CALC(ph, e4, pm) \
    ((AMON && (e4) >= QUIET4) ? 0 : op_out(((ph) >> FREQ_SH) + (U32)((S32)(pm) >> 1), (e4)))

/* ------------------------------------------------------------------ */
/* Chip-wide values for one block                                       */

static unsigned prepare_block(struct Neo060 *N, unsigned n, int single)
{
    unsigned s;
    U32 cum = 0;
    if (single) n = 1;
    for (s = 0; s < n; s++)
    {
        N->egcum[s] = (U16)cum;
        N->am_s[s] = (U8)N->LFO_AM;
        N->pm_s[s] = (U8)N->LFO_PM;
        /* advance_lfo */
        if (N->lfo_timer_overflow)
        {
            N->lfo_timer += N->lfo_timer_add;
            while (N->lfo_timer >= N->lfo_timer_overflow)
            {
                N->lfo_timer -= N->lfo_timer_overflow;
                N->lfo_cnt = (N->lfo_cnt + 1) & 127;
                if (N->lfo_cnt < 64)
                    N->LFO_AM = (N->lfo_cnt ^ 63) << 1;
                else
                    N->LFO_AM = (N->lfo_cnt & 63) << 1;
                N->LFO_PM = N->lfo_cnt >> 2;
            }
        }
        /* envelope clock */
        N->eg_timer += N->eg_timer_add;
        while (N->eg_timer >= N->eg_timer_overflow)
        {
            N->eg_timer -= N->eg_timer_overflow;
            cum++;
        }
        /* key_csm shift and INTERNAL_TIMER_A without CSM mode: status only.
         * With CSM mode, single-sample blocks run this in render(). */
        if (!single)
        {
            N->key_csm <<= 1;
            if (N->TAC)
                if ((N->TAC -= N->tac_step) <= 0)
                    TimerAOver(N);
        }
    }
    N->egcum[s] = (U16)cum;
    {
        unsigned k, r = 1;
        N->lchg[0] = 0;
        for (k = 1; k < s; k++)
            if (N->pm_s[k] != N->pm_s[k-1])
                N->lchg[r++] = (U16)k;
        N->lchg[r] = 0xffff;
        N->nruns = r;
    }
    return s;
}

/* Phase steps per run of samples with the same LFO PM value:
 * update_phase_lfo_channel(). */
static void pm_runs(struct Neo060 *N, Ch *CH)
{
    unsigned r;
    U32 fc0 = CH->block_fnum;
    for (r = 0; r < N->nruns; r++)
    {
        U32 *inc = N->runinc[r];
        S32 off = lfo_pm_table[((fc0 & 0x7f0) << 4) + CH->pms + N->pm_s[N->lchg[r]]];
        if (off)
        {
            int finc, j;
            U8 blk = fc0 >> 11;
            U8 kc = CH->kcode;
            U32 fn = ((fc0 << 1) + off) & 0xfff;
            U32 fc = (N->fn_table[fn]>>(7-blk));
            for (j = 0; j < 4; j++)
            {
                finc = fc + CH->SLOT[j].DT[kc];
                if (finc < 0) finc += N->fn_max;
                inc[j] = ((finc * CH->SLOT[j].mul) >> 1);
            }
        }
        else
        {
            inc[0] = CH->SLOT[0].Incr; inc[1] = CH->SLOT[1].Incr;
            inc[2] = CH->SLOT[2].Incr; inc[3] = CH->SLOT[3].Incr;
        }
    }
}

/* ------------------------------------------------------------------ */
/* Envelope clock inside a block                                        */

N_INLINE U32 next_tick(const Ch *c, U32 eg_base, U32 done)
{
    U32 cnt = eg_base + done;
    if (c->cmask == 0xffffffffu)
        return 0xffffffffu;
    return ((cnt | c->cmask) + 1) - eg_base;
}

N_NOINLINE U32 chan_ticks(Ch *c, U32 eg_base, U32 from, U32 to)
{
    U32 t;
    for (t = from + 1; t <= to; t++)
    {
        U32 cnt = eg_base + t;
        if (!(cnt & c->cmask))
            eg_chan(c, cnt);
    }
    return next_tick(c, eg_base, to);
}

N_INLINE U32 base4(const Slot *s, int AMON)
{
    U32 e = s->vol_out;
    if (!AMON && e > ENV_QUIET) e = ENV_QUIET;
    return e << 2;
}

/* ------------------------------------------------------------------ */
/* FM channel kernel (no SSG-EG, no 3-slot PM). ALG and AMON constant.   */

N_INLINE void chan_block(struct Neo060 *N, Ch *c, unsigned n, int *outl, int *outr,
                         const U16 *chg, const U32 (*sets)[4], U32 pl, U32 pr,
                         const U32 eg_base, const int ALG, const int AMON)
{
    Slot *o0 = &c->SLOT[0], *o1 = &c->SLOT[1], *o2 = &c->SLOT[2], *o3 = &c->SLOT[3];
    U32 p0 = o0->phase, p1 = o1->phase, p2 = o2->phase, p3 = o3->phase;
    U32 b0 = base4(o0, AMON), b1 = base4(o1, AMON), b2 = base4(o2, AMON), b3 = base4(o3, AMON);
    S32 f0 = c->op1_out[0], f1 = c->op1_out[1], mv = c->mem_value;
    const U32 fbs = (U32)(FREQ_SH - c->FB);
    const U32 fbm = (c->FB < SIN_BITS) ? 0xffffffffu : 0;
    const U32 amsh = c->ams;
    const U32 m0 = o0->AMmask, m1 = o1->AMmask, m2 = o2->AMmask, m3 = o3->AMmask;
    const U16 *egcum = N->egcum;
    const U8 *am = N->am_s;
    U32 tq = next_tick(c, eg_base, 0);
    unsigned s = 0;

    while (s < n)
    {
    const U32 i0 = sets[0][0], i1 = sets[0][1], i2 = sets[0][2], i3 = sets[0][3];
    unsigned end = chg[1] < n ? chg[1] : n;
    ++sets; ++chg;
    for (; s < end; s++)
    {
        U32 e0 = b0, e1 = b1, e2 = b2, e3 = b3;
        S32 P, out, x1, x2;
        if (AMON)
        {
            U32 AM4 = ((U32)am[s] >> amsh) << 2;
            e0 += AM4 & m0; e1 += AM4 & m1; e2 += AM4 & m2; e3 += AM4 & m3;
        }
        /* M1 with feedback (op_calc1); its output is used at once */
        if (AMON && e0 >= QUIET4)
            P = 0;
        else
        {
            U32 pm = ((U32)(f0 + f1) << (fbs & 31)) & fbm;
            P = op_out(((p0 & ~(U32)FREQ_MASK) + pm) >> FREQ_SH, e0);
        }
        f0 = f1; f1 = P;

        /* setup_connection() signal flow, same as chan_calc() */
        switch (ALG)
        {
        case 0:
            x1 = CALC(p1, e1, mv);
            x2 = CALC(p2, e2, P);
            out = 0; mv = x2;
            break;
        case 1:
            x1 = CALC(p1, e1, mv);
            x2 = CALC(p2, e2, 0);
            out = 0; mv = P + x2;
            break;
        case 2:
            x1 = CALC(p1, e1, mv);
            x2 = CALC(p2, e2, 0);
            out = 0; mv = x2;
            x1 = P + x1;
            break;
        case 3:
            x1 = CALC(p1, e1, 0);
            x2 = CALC(p2, e2, P);
            x1 = mv + x1;
            out = 0; mv = x2;
            break;
        case 4:
            x1 = CALC(p1, e1, 0);
            x2 = CALC(p2, e2, P);
            out = x2;
            break;
        case 5:
            x1 = CALC(p1, e1, mv);
            x2 = CALC(p2, e2, P);
            out = x1 + x2; x1 = P;
            mv = P;
            break;
        case 6:
            x1 = CALC(p1, e1, 0);
            x2 = CALC(p2, e2, P);
            out = x1 + x2; x1 = 0;
            break;
        default:
            x1 = CALC(p1, e1, 0);
            x2 = CALC(p2, e2, 0);
            out = P + x1 + x2; x1 = 0;
            break;
        }
        out += CALC(p3, e3, x1);
        outl[s] += out & pl;
        outr[s] += out & pr;

        /* phase generator */
        p0 += i0; p1 += i1; p2 += i2; p3 += i3;

        /* envelope clock ticks of this sample (after chan_calc) */
        if (egcum[s+1] >= tq)
        {
            tq = chan_ticks(c, eg_base, egcum[s], egcum[s+1]);
            b0 = base4(o0, AMON); b1 = base4(o1, AMON); b2 = base4(o2, AMON); b3 = base4(o3, AMON);
        }
    }
    }
    o0->phase = p0; o1->phase = p1; o2->phase = p2; o3->phase = p3;
    c->op1_out[0] = f0; c->op1_out[1] = f1; c->mem_value = mv;
}

/* ------------------------------------------------------------------ */
/* Straight per-sample path: chan_calc(), update_ssg_eg_channel(),      */
/* update_phase_lfo_*() and advance_eg_channel() in the original order.  */

static S32 gen_calc(U32 phase, U32 env, S32 pm)
{
    U32 idx = (U32)(((S32)((phase & ~(U32)FREQ_MASK) + ((U32)pm<<15))) >> FREQ_SH);
    U32 q;
    S32 v;
    if (env >= ENV_QUIET) return 0;
    q = (env<<2) + sin_mag[idx & (SIN_LEN/2-1)];
    if (q >= TL_TAB_LEN/2) return 0;
    v = (S32)(tl_base[q & (TL_RES_LEN-1)] >> (q>>8));
    return (idx & (SIN_LEN/2)) ? -v : v;
}

static S32 gen_calc1(U32 phase, U32 env, S32 pm)
{
    U32 idx = (U32)(((S32)((phase & ~(U32)FREQ_MASK) + (U32)pm)) >> FREQ_SH);
    U32 q;
    S32 v;
    q = (env<<2) + sin_mag[idx & (SIN_LEN/2-1)];
    if (q >= TL_TAB_LEN/2) return 0;
    v = (S32)(tl_base[q & (TL_RES_LEN-1)] >> (q>>8));
    return (idx & (SIN_LEN/2)) ? -v : v;
}

static void phase_lfo_slot(struct Neo060 *N, Slot *SLOT, U32 pm, U8 kc, U32 fc)
{
    S32 off = lfo_pm_table[((fc & 0x7f0) << 4) + pm];
    if (off)
    {
        int finc;
        U8 blk = fc >> 11;
        U32 fn = ((fc << 1) + off) & 0xfff;
        finc = (N->fn_table[fn]>>(7-blk)) + SLOT->DT[kc];
        if (finc < 0) finc += N->fn_max;
        SLOT->phase += ((finc * SLOT->mul) >> 1);
    }
    else
        SLOT->phase += SLOT->Incr;
}

static void chan_generic(struct Neo060 *N, Ch *CH, int chnum, unsigned n, int *outl, int *outr, U32 eg_base)
{
    unsigned s;
    U32 pl = N->pan[chnum*2], pr = N->pan[chnum*2+1];
    for (s = 0; s < n; s++)
    {
        S32 out = 0, m2 = 0, c1 = 0, c2 = 0, mem = 0, carrier = 0, x;
        U32 AM = (U32)N->am_s[s] >> CH->ams;
        U32 eg_out;
        S32 *sink;

        ssg_eg_chan(CH);

        /* mem_connect */
        switch (CH->ALGO)
        {
        case 3: c2 = CH->mem_value; break;
        case 4: case 6: case 7: mem = CH->mem_value; break;
        default: m2 = CH->mem_value; break;
        }
        eg_out = CH->SLOT[SLOT1].vol_out + (AM & CH->SLOT[SLOT1].AMmask);
        if (eg_out < ENV_QUIET)
        {
            if (CH->FB < SIN_BITS)
                out = (S32)((U32)(CH->op1_out[0] + CH->op1_out[1]) << (FREQ_SH - CH->FB));
            out = gen_calc1(CH->SLOT[SLOT1].phase, eg_out, out);
        }
        CH->op1_out[0] = CH->op1_out[1];
        CH->op1_out[1] = out;
        switch (CH->ALGO)          /* *connect1 = out */
        {
        case 0: case 3: case 4: case 6: c1 = out; break;
        case 1: mem = out; break;
        case 2: c2 = out; break;
        case 5: mem = c1 = c2 = out; break;
        default: carrier = out; break;
        }
        /* SLOT3 (M2) -> connect3 */
        eg_out = CH->SLOT[SLOT3].vol_out + (AM & CH->SLOT[SLOT3].AMmask);
        if (eg_out < ENV_QUIET)
        {
            x = gen_calc(CH->SLOT[SLOT3].phase, eg_out, m2);
            sink = (CH->ALGO >= 5) ? &carrier : &c2;
            *sink += x;
        }
        /* SLOT2 (C1) -> connect2 */
        eg_out = CH->SLOT[SLOT2].vol_out + (AM & CH->SLOT[SLOT2].AMmask);
        if (eg_out < ENV_QUIET)
        {
            x = gen_calc(CH->SLOT[SLOT2].phase, eg_out, c1);
            sink = (CH->ALGO >= 4) ? &carrier : &mem;
            *sink += x;
        }
        /* SLOT4 (C2) -> carrier */
        eg_out = CH->SLOT[SLOT4].vol_out + (AM & CH->SLOT[SLOT4].AMmask);
        if (eg_out < ENV_QUIET)
            carrier += gen_calc(CH->SLOT[SLOT4].phase, eg_out, c2);
        CH->mem_value = mem;

        if (CH->pms)
        {
            if ((N->mode & 0xC0) && (CH == &N->CH[2]))
            {
                U8 kc = CH->kcode;
                U32 pm = CH->pms + N->pm_s[s];
                phase_lfo_slot(N, &CH->SLOT[SLOT1], pm, kc, N->sl3_block_fnum[1]);
                phase_lfo_slot(N, &CH->SLOT[SLOT2], pm, kc, N->sl3_block_fnum[2]);
                phase_lfo_slot(N, &CH->SLOT[SLOT3], pm, kc, N->sl3_block_fnum[0]);
                phase_lfo_slot(N, &CH->SLOT[SLOT4], pm, kc, CH->block_fnum);
            }
            else
            {
                U32 fc = CH->block_fnum;
                S32 off = lfo_pm_table[((fc & 0x7f0) << 4) + CH->pms + N->pm_s[s]];
                if (off)
                {
                    int finc, j;
                    U8 blk = fc >> 11;
                    U8 kc = CH->kcode;
                    U32 fn = ((fc << 1) + off) & 0xfff;
                    fc = (N->fn_table[fn]>>(7-blk));
                    for (j = 0; j < 4; j++)
                    {
                        finc = fc + CH->SLOT[j].DT[kc];
                        if (finc < 0) finc += N->fn_max;
                        CH->SLOT[j].phase += ((finc * CH->SLOT[j].mul) >> 1);
                    }
                }
                else
                {
                    CH->SLOT[0].phase += CH->SLOT[0].Incr; CH->SLOT[1].phase += CH->SLOT[1].Incr;
                    CH->SLOT[2].phase += CH->SLOT[2].Incr; CH->SLOT[3].phase += CH->SLOT[3].Incr;
                }
            }
        }
        else
        {
            CH->SLOT[0].phase += CH->SLOT[0].Incr; CH->SLOT[1].phase += CH->SLOT[1].Incr;
            CH->SLOT[2].phase += CH->SLOT[2].Incr; CH->SLOT[3].phase += CH->SLOT[3].Incr;
        }

        outl[s] += carrier & pl;
        outr[s] += carrier & pr;

        {
            U32 t;
            for (t = N->egcum[s] + 1; t <= N->egcum[s+1]; t++)
            {
                U32 cnt = eg_base + t;
                eg_slot(&CH->SLOT[0], cnt); eg_slot(&CH->SLOT[1], cnt);
                eg_slot(&CH->SLOT[2], cnt); eg_slot(&CH->SLOT[3], cnt);
            }
        }
    }
    ch_refresh_mask(CH);
}

#define CHAN_CASES(AMON) \
    switch (c->ALGO) { \
    case 0: chan_block(N, c, n, l, r, chg, sets, pl, pr, eg0, 0, AMON); break; \
    case 1: chan_block(N, c, n, l, r, chg, sets, pl, pr, eg0, 1, AMON); break; \
    case 2: chan_block(N, c, n, l, r, chg, sets, pl, pr, eg0, 2, AMON); break; \
    case 3: chan_block(N, c, n, l, r, chg, sets, pl, pr, eg0, 3, AMON); break; \
    case 4: chan_block(N, c, n, l, r, chg, sets, pl, pr, eg0, 4, AMON); break; \
    case 5: chan_block(N, c, n, l, r, chg, sets, pl, pr, eg0, 5, AMON); break; \
    case 6: chan_block(N, c, n, l, r, chg, sets, pl, pr, eg0, 6, AMON); break; \
    default: chan_block(N, c, n, l, r, chg, sets, pl, pr, eg0, 7, AMON); break; \
    }

N_NOINLINE void render_chan(struct Neo060 *N, int chnum, unsigned n, int *l, int *r, U32 eg0, int single)
{
    static const U16 nochg[2] = { 0, 0xffff };
    Ch *c = &N->CH[chnum];
    const U16 *chg;
    const U32 (*sets)[4];
    U32 pl = N->pan[chnum*2], pr = N->pan[chnum*2+1];
    int amon;

    if (single
        || ((c->SLOT[0].ssg | c->SLOT[1].ssg | c->SLOT[2].ssg | c->SLOT[3].ssg) & 0x08)
        || (c->pms && (N->mode & 0xC0) && chnum == 2))
    {
        chan_generic(N, c, chnum, n, l, r, eg0);
        return;
    }

#ifndef NEO060_NO_IDLE_SKIP
    /* All four operators off and no feedback history: the original core
     * gives zero output and no envelope change; only silent phases move,
     * and FM_KEYON resets them before they can be heard. */
    if (!(c->SLOT[0].state | c->SLOT[1].state | c->SLOT[2].state | c->SLOT[3].state)
        && !c->op1_out[0] && !c->op1_out[1])
    {
        switch (c->ALGO)
        {
        case 0: case 1: case 2: case 3: case 5:
            c->mem_value = 0;
            break;
        }
        return;
    }
#endif

    amon = c->ams < 8 && (c->SLOT[0].AMmask | c->SLOT[1].AMmask | c->SLOT[2].AMmask | c->SLOT[3].AMmask);

    if (c->pms)
    {
        pm_runs(N, c);
        chg = N->lchg;
        sets = (const U32 (*)[4])N->runinc;
    }
    else
    {
        c->inc[0] = c->SLOT[0].Incr; c->inc[1] = c->SLOT[1].Incr;
        c->inc[2] = c->SLOT[2].Incr; c->inc[3] = c->SLOT[3].Incr;
        chg = nochg;
        sets = (const U32 (*)[4])&c->inc;
    }
    if (amon) { CHAN_CASES(1) } else { CHAN_CASES(0) }
}

/* ADPCM-A channel for a block: ADPCMA_calc_chan() with state in locals. */
N_NOINLINE void adpcm_block(struct Neo060 *N, AChan *ch, unsigned n, int *l, int *r)
{
    unsigned s;
    U32 now_step = ch->now_step, now_addr = ch->now_addr;
    const U32 step_add = ch->step;
    const U32 endm = (ch->end<<1) & ((1<<21)-1);
    S32 acc = ch->adpcm_acc, stp = ch->adpcm_step, aout = ch->adpcm_out;
    U8 data8 = ch->now_data;
    const int tol = (ch->pan & 2) != 0, tor = (ch->pan & 1) != 0;
    const U8 *buf = N->pcmbuf;
    const U32 size = N->pcm_size;
    int alive = 1;

    for (s = 0; s < n; s++)
    {
        if (alive)
        {
            now_step += step_add;
            if (now_step >= (1<<ADPCM_SHIFT))
            {
                U32 k = now_step >> ADPCM_SHIFT;
                now_step &= (1<<ADPCM_SHIFT)-1;
                do
                {
                    U8 d;
                    if ((now_addr & ((1<<21)-1)) == endm)
                    {
                        ch->flag = 0;
                        N->adpcm_arrivedEndAddress |= ch->flagMask;
                        alive = 0;
                        break;
                    }
                    if (now_addr & 1)
                        d = data8 & 0x0f;
                    else
                    {
                        data8 = (now_addr>>1) < size ? buf[now_addr>>1] : 0xFF;
                        d = (data8 >> 4) & 0x0f;
                    }
                    now_addr++;
                    acc += jedi_table[stp + d];
                    acc &= 0xfff;
                    if (acc & 0x800) acc |= ~0xfff;
                    stp = next_step[stp + d];
                } while (--k);
                if (!alive)
                    break;      /* the original returns before adding the output */
                aout = ((acc * ch->vol_mul) >> ch->vol_shift) & ~3;
            }
        }
        if (tol) l[s] += aout << 1;
        if (tor) r[s] += aout << 1;
    }
    ch->now_step = now_step; ch->now_addr = now_addr;
    ch->adpcm_acc = acc; ch->adpcm_step = stp; ch->adpcm_out = aout;
    ch->now_data = data8;
}

/* ADPCM-B (DELTA-T) playing from ROM, for a block:
 * YM_DELTAT_synthesis_from_external_memory() with state in locals, and the
 * (out_delta[side] + out_delta[centre]) >> 8 mix of ym2610_update_one().
 * Other DELTA-T modes go through YM_DELTAT_ADPCM_CALC() per sample. */
#define DT_DELTA_MAX (24576)
#define DT_DELTA_MIN (127)
#define DT_DELTA_DEF (127)
#define DT_DECODE_MAX (32767)
#define DT_DECODE_MIN (-32768)
static const INT32 dt_tableB1[16] = { 1, 3, 5, 7, 9, 11, 13, 15, -1, -3, -5, -7, -9, -11, -13, -15 };
static const INT32 dt_tableB2[16] = { 57, 57, 57, 57, 77, 102, 128, 153, 57, 57, 57, 57, 77, 102, 128, 153 };

N_NOINLINE void deltat_block(struct Neo060 *N, unsigned n, int *l, int *r)
{
    YM_DELTAT *D = &N->deltaT;
    unsigned s;
    if ((D->portstate & 0xe0) != 0xa0)
    {
        for (s = 0; s < n && (D->portstate & 0x80); s++)
        {
            N->out_delta[OUTD_LEFT] = N->out_delta[OUTD_RIGHT] = N->out_delta[OUTD_CENTER] = 0;
            YM_DELTAT_ADPCM_CALC(D);
            l[s] += (N->out_delta[OUTD_LEFT]  + N->out_delta[OUTD_CENTER])>>8;
            r[s] += (N->out_delta[OUTD_RIGHT] + N->out_delta[OUTD_CENTER])>>8;
        }
        return;
    }
    {
        const unsigned side = (unsigned)(D->pan - D->output_pointer);
        const int tol = (side & 2) != 0, tor = (side & 1) != 0;
        U32 now_step = D->now_step, now_addr = D->now_addr;
        S32 acc = D->acc, adpcmd = D->adpcmd, prev_acc = D->prev_acc, adpcml = D->adpcml;
        U8 now_data = D->now_data;
        const U32 stepadd = D->step, lim2 = D->limit<<1, end2 = D->end<<1, start2 = D->start<<1;
        const U32 mmask = D->memory_mask, amask = D->address_mask;
        const U8 *mem = D->memory;
        const S32 vol = D->volume;
        const int repeat = (D->portstate & 0x10) != 0;
        int stopped = 0;
        for (s = 0; s < n; s++)
        {
            now_step += stepadd;
            if (now_step >= (1<<16))
            {
                U32 k = now_step >> 16;
                now_step &= (1<<16)-1;
                do
                {
                    int data;
                    if (now_addr == lim2)
                        now_addr = 0;
                    if (now_addr == end2)
                    {
                        if (repeat)
                        {
                            now_addr = start2;
                            acc      = 0;
                            adpcmd   = DT_DELTA_DEF;
                            prev_acc = 0;
                        }
                        else
                        {
                            if (D->status_set_handler != NULL && D->status_change_EOS_bit)
                                (D->status_set_handler)(D->status_change_which_chip, D->status_change_EOS_bit);
                            D->PCM_BSY = 0;
                            D->portstate = 0;
                            adpcml = 0;
                            prev_acc = 0;
                            stopped = 1;
                            break;
                        }
                    }
                    if (now_addr & 1)
                        data = now_data & 0x0f;
                    else
                    {
                        now_data = mem[(now_addr>>1) & mmask];
                        data = now_data >> 4;
                    }
                    now_addr++;
                    now_addr &= amask;
                    prev_acc = acc;
                    acc += (dt_tableB1[data] * adpcmd / 8);
                    if (acc > DT_DECODE_MAX) acc = DT_DECODE_MAX;
                    else if (acc < DT_DECODE_MIN) acc = DT_DECODE_MIN;
                    adpcmd = (adpcmd * dt_tableB2[data]) / 64;
                    if (adpcmd > DT_DELTA_MAX) adpcmd = DT_DELTA_MAX;
                    else if (adpcmd < DT_DELTA_MIN) adpcmd = DT_DELTA_MIN;
                } while (--k);
                if (stopped)
                    break;      /* the original returns without output */
            }
            adpcml = prev_acc * (int)((1<<16) - now_step);
            adpcml += (acc * (int)now_step);
            adpcml = (adpcml>>16) * (int)vol;
            if (tol) l[s] += adpcml >> 8;
            if (tor) r[s] += adpcml >> 8;
        }
        D->now_step = now_step; D->now_addr = now_addr;
        D->acc = acc; D->adpcmd = adpcmd; D->prev_acc = prev_acc; D->adpcml = adpcml;
        D->now_data = now_data;
    }
}

/* SSG for a block: EPSG_calc_stereo() with quality 0 and the YM2610 set-up
 * (centre panning = x*65536>>16 = x, both sides, no 3-channel PCM), with
 * the EMU2149 state in locals. Any other set-up uses EPSG_calc_stereo(). */
#define GETA_BITS 24
N_NOINLINE void ssg_block(EPSG *psg, unsigned n, DEV_SMPL *L, DEV_SMPL *R)
{
    unsigned s, i;
    for (i = 0; i < 3; i++)
        if (psg->stereo_mask[i] != 0x03 || psg->pan[i][0] != 0x10000 || psg->pan[i][1] != 0x10000)
            break;
    if (psg->quality || psg->pcm3ch || i < 3)
    {
        DEV_SMPL *o[2];
        o[0] = L; o[1] = R;
        EPSG_calc_stereo(psg, n, o);
        return;
    }
    {
        U32 base_count = psg->base_count;
        const U32 base_incr = psg->base_incr;
        U32 env_count = psg->env_count;
        U8 env_ptr = psg->env_ptr, env_face = psg->env_face, env_pause = psg->env_pause;
        const U8 env_continue = psg->env_continue, env_alternate = psg->env_alternate, env_hold = psg->env_hold;
        const U32 env_dec = psg->env_freq ? psg->env_freq : 1;
        U8 noise_count = psg->noise_count;
        U32 noise_seed = psg->noise_seed;
        const U8 noise_dec = psg->noise_freq ? psg->noise_freq : (1<<1);
        U16 c0 = psg->count[0], c1 = psg->count[1], c2 = psg->count[2];
        U8 e0 = psg->edge[0], e1 = psg->edge[1], e2 = psg->edge[2];
        const U16 f0 = psg->freq[0], f1 = psg->freq[1], f2 = psg->freq[2];
        const U8 t0 = psg->tmask[0], t1 = psg->tmask[1], t2 = psg->tmask[2];
        const U8 n0 = psg->nmask[0], n1 = psg->nmask[1], n2 = psg->nmask[2];
        const U8 v0 = psg->volume[0], v1 = psg->volume[1], v2 = psg->volume[2];
        const U32 mask = psg->mask;
        const uint32_t *voltbl = psg->voltbl;
        S16 o0 = psg->ch_out[0], o1 = psg->ch_out[1], o2 = psg->ch_out[2];
        for (s = 0; s < n; s++)
        {
            U32 incr;
            int noise;
            base_count += base_incr;
            incr = base_count >> GETA_BITS;
            base_count &= (1 << GETA_BITS) - 1;

            env_count += incr;
            while (env_count >= 0x10000)
            {
                if (!env_pause)
                {
                    if (env_face) env_ptr = (env_ptr + 1) & 0x3f;
                    else env_ptr = (env_ptr + 0x3f) & 0x3f;
                }
                if (env_ptr & 0x20)
                {
                    if (env_continue)
                    {
                        if (env_alternate^env_hold) env_face ^= 1;
                        if (env_hold) env_pause = 1;
                        env_ptr = env_face ? 0 : 0x1f;
                    }
                    else
                    {
                        env_pause = 1;
                        env_ptr = 0;
                    }
                }
                env_count -= env_dec;
            }

            noise_count += incr;
            if (noise_count & 0x40)
            {
                if (noise_seed & 1)
                    noise_seed ^= 0x24000;
                noise_seed >>= 1;
                noise_count -= noise_dec;
            }
            noise = noise_seed & 1;

#define SSG_CH(I, C, E, F, T, NM, V, O) \
            C += incr; \
            if (C & 0x1000) \
            { \
                if (F > 1) { E = !E; C -= F; } \
                else E = 1; \
            } \
            O = 0; \
            if (!(mask & EPSG_MASK_CH(I)) && (T || E) && (NM || noise)) \
                O = (S16)((V & 32) ? (voltbl[env_ptr] << 5) : (voltbl[V & 31] << 5));
            SSG_CH(0, c0, e0, f0, t0, n0, v0, o0)
            SSG_CH(1, c1, e1, f1, t1, n1, v1, o1)
            SSG_CH(2, c2, e2, f2, t2, n2, v2, o2)
#undef SSG_CH
            L[s] = R[s] = (DEV_SMPL)o0 + o1 + o2;
        }
        psg->base_count = base_count;
        psg->env_count = env_count;
        psg->env_ptr = env_ptr; psg->env_face = env_face; psg->env_pause = env_pause;
        psg->noise_count = noise_count; psg->noise_seed = noise_seed;
        psg->count[0] = c0; psg->count[1] = c1; psg->count[2] = c2;
        psg->edge[0] = e0; psg->edge[1] = e1; psg->edge[2] = e2;
        psg->ch_out[0] = o0; psg->ch_out[1] = o1; psg->ch_out[2] = o2;
    }
}

/* ------------------------------------------------------------------ */
/* Mixing: neo_core_render()                                            */

static S32 mix_gain(S32 fm, S32 ssg, const struct Neo060 *c)
{
    S64 v = ((S64)fm*(S64)c->fmweight + (S64)ssg*(S64)c->ssgweight);
    if (v < 0) v += (S64)c->divisor - 1;
    v >>= c->mix_shift;
    return v > 2147483647 ? 2147483647 : v < (-2147483647-1) ? (-2147483647-1) : (S32)v;
}

static S32 mix_three(S32 fm, S32 ssg, const struct Neo060 *c)
{
    S32 triple;
    if ((U32)ssg + 98304U > 196608U) return mix_gain(fm, ssg, c);
    triple = ssg*3;
    if (triple > 0 && fm > 2147483647-triple) return 2147483647;
    if (triple < 0 && fm < (-2147483647-1)-triple) return (-2147483647-1);
    return fm + triple;
}

static void render_part(struct Neo060 *N, unsigned n, int *l, int *r, int single)
{
    unsigned i, j;
    U32 eg0 = N->eg_cnt;
    n = prepare_block(N, n, single);
    for (i = 0; i < n; i++) { l[i] = 0; r[i] = 0; }
    render_chan(N, 1, n, l, r, eg0, single);
    render_chan(N, 2, n, l, r, eg0, single);
    render_chan(N, 4, n, l, r, eg0, single);
    render_chan(N, 5, n, l, r, eg0, single);
    if (N->deltaT.portstate & 0x80)
        deltat_block(N, n, l, r);
    for (j = 0; j < 6; j++)
        if (N->adpcm[j].flag)
            adpcm_block(N, &N->adpcm[j], n, l, r);
    N->eg_cnt = eg0 + N->egcum[n];
    if (single)
    {
        /* SL3.key_csm <<= 1; INTERNAL_TIMER_A; CSM key-off, as in update */
        N->key_csm <<= 1;
        if (N->TAC)
            if ((N->TAC -= N->tac_step) <= 0)
            {
                TimerAOver(N);
                if ((N->mode & 0xC0) == 0x80)
                    CSMKeyControl(N, &N->CH[2]);
            }
        if (N->key_csm & 2)
        {
            FM_KEYOFF_CSM(&N->CH[2], SLOT1);
            FM_KEYOFF_CSM(&N->CH[2], SLOT2);
            FM_KEYOFF_CSM(&N->CH[2], SLOT3);
            FM_KEYOFF_CSM(&N->CH[2], SLOT4);
            N->key_csm = 0;
            ch_refresh_mask(&N->CH[2]);
        }
    }
}

/* One ym2610_update_one() call of n samples, then EPSG and the mix. */
void neo060_render(struct Neo060 *N, unsigned n, int *l, int *r)
{
    unsigned done = 0, i;
    /* refresh_fc_eg at the start of the update */
    refresh_fc_eg_chan(N, &N->CH[1]);
    refresh_ch2(N);
    refresh_fc_eg_chan(N, &N->CH[4]);
    refresh_fc_eg_chan(N, &N->CH[5]);
    while (done < n)
    {
        int single = ((N->mode & 0xC0) == 0x80) || N->key_csm;
        unsigned k = n - done;
        if (k > N_BLOCK) k = N_BLOCK;
        if (single) k = 1;
        render_part(N, k, l + done, r + done, single);
        done += k;
    }
    /* INTERNAL_TIMER_B(&OPN->ST, length) */
    if (N->TBC)
        if ((N->TBC -= (int)(N->freqbase*4096*n)) <= 0)
            TimerBOver(N);

    ssg_block(N->ssg, n, N->sl, N->sr);
    if (N->fmweight == 1 && N->ssgweight == 1 && N->divisor == 2)
    {
        for (i = 0; i < n; i++) { l[i] = (l[i]+N->sl[i])/2; r[i] = (r[i]+N->sr[i])/2; }
    }
    else if (N->fmweight == 1 && N->ssgweight == 3 && N->divisor == 1)
    {
        for (i = 0; i < n; i++) { l[i] = mix_three(l[i], N->sl[i], N); r[i] = mix_three(r[i], N->sr[i], N); }
    }
    else if (N->fmweight == 128 && N->ssgweight == 131 && N->divisor == 128)
    {
        for (i = 0; i < n; i++) { l[i] = (l[i]*128+N->sl[i]*131)/128; r[i] = (r[i]*128+N->sr[i]*131)/128; }
    }
    else
        for (i = 0; i < n; i++) { l[i] = mix_gain(l[i], N->sl[i], N); r[i] = mix_gain(r[i], N->sr[i], N); }
}

/* Same rule as neo_core_activity() */
void neo060_activity(const struct Neo060 *c, unsigned *first, unsigned *second)
{
    unsigned a = 0, b = 0, i, j;
    static const unsigned map[4] = {1,2,4,5};
    static const unsigned carriers[8] = {8,8,8,8,12,14,14,15};
    if (c)
    {
        for (i = 0; i < 4; i++)
        {
            const Ch *ch = &c->CH[map[i]];
            if (!c->pan[map[i]*2] && !c->pan[map[i]*2+1]) continue;
            for (j = 0; j < 4; j++)
                if ((carriers[ch->ALGO&7] & (1U<<j)) && ch->SLOT[j].state != EG_OFF && ch->SLOT[j].vol_out < ENV_QUIET)
                {
                    a |= 1U<<i;
                    break;
                }
        }
        for (i = 0; i < 3; i++)
        {
            const EPSG *s = c->ssg;
            unsigned vol = (s->volume[i]&32) ? s->voltbl[s->env_ptr] : s->voltbl[s->volume[i]&31];
            if (!(s->mask&EPSG_MASK_CH(i)) && vol && (!s->tmask[i] || !s->nmask[i])) a |= 1U<<(i+4);
        }
        for (i = 0; i < 6; i++)
            if (c->adpcm[i].flag && c->adpcm[i].vol_mul) b |= 1U<<i;
        if ((c->deltaT.portstate&0x80) && c->deltaT.volume) b |= 64;
    }
    if (first) *first = a;
    if (second) *second = b;
}
