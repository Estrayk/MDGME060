// license:BSD-3-Clause
// copyright-holders:Barry Rodewald
/*
 * MDGME060 "claude060" MSM6258 ADPCM path for the MC68060 without FPU.
 *
 * Decoder: same state machine, tables and integer arithmetic as the MAME /
 * libvgm okim6258 core (vendor/libvgm/emu/cores/okim6258.c), so the output
 * is intended to be bit-identical. tests/x68c_compare.c checks this.
 *
 * x68c_pcm_mix() also performs, in one loop and in the same order, the work
 * that src/x68_engine.cpp does per output sample for the "jarek" core:
 * feeding VGM stream bytes, clocking the decoder, the fixed YM2151/MSM6258
 * mix ((fm*4 + pcm*7)/8) and the final signed 16-bit clamp. The decoder is
 * inlined, its state kept in locals, and no per-tick call or pointer array
 * remains. Run time uses 32-bit integers only.
 */
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "x68c.h"

typedef uint8_t U8;
typedef int16_t S16;
typedef uint32_t U32;

#define COMMAND_STOP     (1 << 0)
#define COMMAND_PLAY     (1 << 1)
#define COMMAND_RECORD   (1 << 2)
#define STATUS_PLAYING   (1 << 1)
#define STATUS_RECORDING (1 << 2)

static const U32 dividers[4] = { 1024, 768, 512, 512 };
static const int index_shift[8] = { -1, -1, -1, -1, 2, 4, 6, 8 };
static int diff_lookup[49*16];
static int tables_computed;

struct X68cPCM {
    U8  status;
    U32 master_clock;
    U32 divider;
    U8  start_divider;
    U8  adpcm_type;
    U8  data_in;
    U8  nibble_shift;
    U8  output_bits;
    S16 output_mask;
    S16 signal;
    S16 step;
    U8  data_buf[8];
    U8  data_in_last;
    U8  data_buf_pos;
    U8  data_empty;
    U8  pan;
    S16 last_smpl;
    U8  clock_buffer[4];
    U32 initial_clock;
};

static void compute_tables(void)
{
    static const int nbl2bit[16][4] =
    {
        { 1, 0, 0, 0}, { 1, 0, 0, 1}, { 1, 0, 1, 0}, { 1, 0, 1, 1},
        { 1, 1, 0, 0}, { 1, 1, 0, 1}, { 1, 1, 1, 0}, { 1, 1, 1, 1},
        {-1, 0, 0, 0}, {-1, 0, 0, 1}, {-1, 0, 1, 0}, {-1, 0, 1, 1},
        {-1, 1, 0, 0}, {-1, 1, 0, 1}, {-1, 1, 1, 0}, {-1, 1, 1, 1}
    };
    int step, nib;
    if (tables_computed)
        return;
    for (step = 0; step <= 48; step++)
    {
        int stepval = (int)floor(16.0 * pow(11.0 / 10.0, (double)step));
        for (nib = 0; nib < 16; nib++)
        {
            diff_lookup[step*16 + nib] = nbl2bit[nib][0] *
                (stepval   * nbl2bit[nib][1] +
                 stepval/2 * nbl2bit[nib][2] +
                 stepval/4 * nbl2bit[nib][3] +
                 stepval/8);
        }
    }
    tables_computed = 1;
}

static U32 get_vclk(const struct X68cPCM *info)
{
    U32 clk_rnd = info->master_clock;
    clk_rnd += info->divider / 2;
    return clk_rnd / info->divider;
}

static U32 rd_le32(const U8 *b)
{
    return (U32)b[0] | ((U32)b[1] << 8) | ((U32)b[2] << 16) | ((U32)b[3] << 24);
}

static void wr_le32(U8 *b, U32 v)
{
    b[0] = (U8)v; b[1] = (U8)(v >> 8); b[2] = (U8)(v >> 16); b[3] = (U8)(v >> 24);
}

struct X68cPCM *x68c_pcm_create(unsigned clock, unsigned flags)
{
    struct X68cPCM *info = (struct X68cPCM *)calloc(1, sizeof(struct X68cPCM));
    if (info == NULL)
        return NULL;
    /* same configuration mapping as x68_oki_create() */
    info->initial_clock = clock;
    info->start_divider = (U8)(flags & 3);
    info->adpcm_type = (flags & 4) ? 4 : 3;
    compute_tables();
    info->master_clock = info->initial_clock;
    wr_le32(info->clock_buffer, info->master_clock);
    info->divider = dividers[info->start_divider];
    info->output_bits = (flags & 8) ? 12 : 10;
    info->output_mask = (S16)~((1 << (12 - info->output_bits)) - 1);
    info->signal = -2;
    info->step = 0;
    x68c_pcm_reset(info);
    return info;
}

void x68c_pcm_close(struct X68cPCM *info)
{
    free(info);
}

void x68c_pcm_reset(struct X68cPCM *info)
{
    info->master_clock = info->initial_clock;
    wr_le32(info->clock_buffer, info->master_clock);
    info->divider = dividers[info->start_divider];
    info->signal = -2;
    info->step = 0;
    info->status = 0;
    info->data_in = 0x00;
    info->data_buf[0] = info->data_buf[1] = 0x00;
    info->data_buf_pos = 0x00;
    info->data_empty = 0xFF;
    info->pan = 0x00;
}

static void data_w(struct X68cPCM *info, U8 data)
{
    if (info->data_empty >= 0x04)
        info->data_buf_pos = 0x00;
    info->data_in_last = data;
    info->data_buf[info->data_buf_pos & 0x0F] = data;
    info->data_buf_pos += 0x01;
    info->data_buf_pos &= 0xF7;
    if ((info->data_buf_pos >> 4) == (info->data_buf_pos & 0x0F))
        info->data_buf_pos = (info->data_buf_pos & 0xF0) | ((info->data_buf_pos-1) & 0x07);
    info->data_empty = 0x00;
}

static void ctrl_w(struct X68cPCM *info, U8 data)
{
    if (data & COMMAND_STOP)
    {
        info->status &= ~(STATUS_PLAYING | STATUS_RECORDING);
        return;
    }
    if (data & COMMAND_PLAY)
    {
        if (!(info->status & STATUS_PLAYING))
        {
            info->status |= STATUS_PLAYING;
            info->signal = -2;
            info->step = 0;
            info->nibble_shift = 0;
            info->data_buf[0x00] = data;
            info->data_buf_pos = 0x01;
            info->data_empty = 0x00;
        }
        info->step = 0;
        info->nibble_shift = 0;
    }
    else
        info->status &= ~STATUS_PLAYING;
    if (data & COMMAND_RECORD)
        info->status |= STATUS_RECORDING;
    else
        info->status &= ~STATUS_RECORDING;
}

void x68c_pcm_write(struct X68cPCM *info, unsigned offset, unsigned data)
{
    switch (offset)
    {
    case 0x00: ctrl_w(info, (U8)data); break;
    case 0x01: data_w(info, (U8)data); break;
    case 0x02: info->pan = (U8)data; break;
    case 0x08: case 0x09: case 0x0A:
        info->clock_buffer[offset & 0x03] = (U8)data;
        break;
    case 0x0B:
        info->clock_buffer[offset & 0x03] = (U8)data;
        info->master_clock = rd_le32(info->clock_buffer);
        break;
    case 0x0C:
        info->divider = dividers[data & 0x03];
        break;
    }
}

unsigned x68c_pcm_rate(const struct X68cPCM *info)
{
    return get_vclk(info);
}

static short clip16(int n)
{
    return n > 32767 ? 32767 : n < -32768 ? -32768 : (short)n;
}

void x68c_clip(const int *left, const int *right, short *out, unsigned n)
{
    unsigned i;
    for (i = 0; i < n; i++)
    {
        out[i*2]   = clip16(left[i]);
        out[i*2+1] = clip16(right[i]);
    }
}

/* One decoder clock (okim6258_update with samples=1) on local state. */
#define PCM_TICK() do { \
    if (status & STATUS_PLAYING) { \
        int nibble; S16 sample; \
        if (!nibble_shift) { \
            if (!chip->data_empty) { \
                chip->data_in = chip->data_buf[chip->data_buf_pos >> 4]; \
                chip->data_buf_pos += 0x10; \
                chip->data_buf_pos &= 0x7F; \
                if ((chip->data_buf_pos >> 4) == (chip->data_buf_pos & 0x0F)) \
                    chip->data_empty ++; \
            } else { \
                if (chip->data_empty < 0x80) \
                    chip->data_empty ++; \
            } \
        } \
        nibble = (chip->data_in >> nibble_shift) & 0xf; \
        if (chip->data_empty < 0x02) { \
            int d = diff_lookup[step * 16 + (nibble & 15)]; \
            signal = ((d << 8) + (signal * 245)) >> 8; \
            if (signal > 2047) signal = 2047; \
            else if (signal < -2048) signal = -2048; \
            step += index_shift[nibble & 7]; \
            if (step > 48) step = 48; \
            else if (step < 0) step = 0; \
            chip->last_smpl = signal; \
        } else { \
            if (chip->data_empty & 0x01) { \
                signal = signal * 15 / 16; \
                chip->last_smpl = signal; \
            } \
        } \
        sample = chip->last_smpl; \
        nibble_shift ^= 4; \
        sample &= mask; \
        sample <<= 4; \
        pl = (chip->pan & 0x02) ? 0 : sample; \
        pr = (chip->pan & 0x01) ? 0 : sample; \
    } else { \
        pl = 0; pr = 0; \
    } \
} while (0)

void x68c_pcm_mix(struct X68cPCM *chip, struct X68cStream *st, const unsigned char *bank,
                  unsigned rate, unsigned *oki_phase, unsigned oki_hz,
                  int *pcm_l, int *pcm_r, const int *left, const int *right,
                  short *out, unsigned n)
{
    unsigned i;
    unsigned phase = *oki_phase;
    int pl = *pcm_l, pr = *pcm_r;
    int pl7 = pl * 7, pr7 = pr * 7;
    const U8 status = chip->status;
    U8 nibble_shift = chip->nibble_shift;
    S16 signal = chip->signal;
    S16 step = chip->step;
    const S16 mask = chip->output_mask;
    int active = st->active;
    unsigned sphase = st->phase;
    const unsigned shz = st->hz;

    for (i = 0; i < n; i++)
    {
        if (active)
        {
            sphase += shz;
            while (active && sphase >= rate)
            {
                sphase -= rate;
                /* send_byte(): data_w only touches FIFO fields, not the
                 * decoder state kept in locals. */
                {
                    unsigned ix = st->reverse ? st->count - 1 - st->index : st->index;
                    data_w(chip, bank[st->start + ix * st->step]);
                    if (++st->index == st->count)
                    {
                        if (st->repeat) st->index = 0; else active = 0;
                    }
                }
            }
        }
        phase += oki_hz;
        if (phase >= rate)
        {
            do
            {
                phase -= rate;
                PCM_TICK();
            } while (phase >= rate);
            pl7 = pl * 7;
            pr7 = pr * 7;
        }
        out[i*2]   = clip16((left[i]*4 + pl7)/8);
        out[i*2+1] = clip16((right[i]*4 + pr7)/8);
    }

    st->active = active;
    st->phase = sphase;
    chip->nibble_shift = nibble_shift;
    chip->signal = signal;
    chip->step = step;
    *oki_phase = phase;
    *pcm_l = pl;
    *pcm_r = pr;
}
