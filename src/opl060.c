/* MDGME060 - YM3812 (OPL2) core "claude060" for the MC68060.
 *
 * The chip model, tables and register handling are those of the FMOPL
 * 0.37a code used by AdPlug (vendor/adplug/fmopl.c, Tatsuyuki Satoh), with
 * the five OPL_OPT_* optimizations of this project. That file is compiled a
 * second time inside this one with its public names prefixed opl060_, so
 * both cores can live in one program. Only the sample generation is new:
 * channel by channel over blocks, envelope values held constant over runs of
 * samples, LFO values held over runs, operator state in locals. The rhythm
 * channels (when rhythm mode is on) use the original per-sample code, which
 * also keeps the rand() noise sequence unchanged.
 *
 * Output is identical to YM3812UpdateOne() of vendor/adplug/fmopl.c.
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2.1 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 */

#define OPLCreate            opl060_OPLCreate
#define OPLDestroy           opl060_OPLDestroy
#define OPLResetChip         opl060_OPLResetChip
#define OPLWrite             opl060_OPLWrite
#define OPLRead              opl060_OPLRead
#define OPLTimerOver         opl060_OPLTimerOver
#define OPLSetTimerHandler   opl060_OPLSetTimerHandler
#define OPLSetIRQHandler     opl060_OPLSetIRQHandler
#define OPLSetUpdateHandler  opl060_OPLSetUpdateHandler
#define OPLSetPortHandler    opl060_OPLSetPortHandler
#define OPLSetKeyboardHandler opl060_OPLSetKeyboardHandler
#define YM3812UpdateOne      opl060_YM3812UpdateOne_ref
#define Y8950UpdateOne       opl060_Y8950UpdateOne
#define MD_OPLActivity       opl060_MD_OPLActivity
#define ams_table            opl060_ams_table
#define vib_table            opl060_vib_table
#define SLOT7_1              opl060_SLOT7_1
#define SLOT7_2              opl060_SLOT7_2
#define SLOT8_1              opl060_SLOT8_1
#define SLOT8_2              opl060_SLOT8_2

#include "fmopl.c"

#include "opl060.h"

/* ------------------------------------------------------------------------ */

enum { O6_BLK = 256, O6_BIG = 0x40000000 };

/* Envelope of one slot for the next samples.
 * base: TLL + ENV_CURVE value (without LFO AM), valid for rem samples.
 * pre:  the next sample ends an envelope phase; OPL_CALC_SLOT's work for it
 *       has already been done on the slot (then rem is 1). */
typedef struct { UINT32 base; int rem; int pre; } o6_env;

static void o6_env_calc( OPL_SLOT *SLOT, o6_env *e )
{
	INT32 const evc = SLOT->evc, evs = SLOT->evs, eve = SLOT->eve;
	INT32 const next = evc + evs;
	if( next >= eve )
	{
		/* as OPL_CALC_SLOT */
		SLOT->evc = next;
		switch( SLOT->evm ){
		case ENV_MOD_AR: /* ATTACK -> DECAY1 */
			SLOT->evm = ENV_MOD_DR;
			SLOT->evc = EG_DST;
			SLOT->eve = SLOT->SL;
			SLOT->evs = SLOT->evsd;
			break;
		case ENV_MOD_DR: /* DECAY -> SL or RR */
			SLOT->evc = SLOT->SL;
			SLOT->eve = EG_DED;
			if(SLOT->eg_typ)
			{
				SLOT->evs = 0;
			}
			else
			{
				SLOT->evm = ENV_MOD_RR;
				SLOT->evs = SLOT->evsr;
			}
			break;
		case ENV_MOD_RR: /* RR -> OFF */
			SLOT->evc = EG_OFF;
			SLOT->eve = EG_OFF+1;
			SLOT->evs = 0;
			break;
		}
		e->base = SLOT->TLL + ENV_CURVE[SLOT->evc>>ENV_BITS];
		e->rem = 1;
		e->pre = 1;
		return;
	}
	e->base = SLOT->TLL + ENV_CURVE[next>>ENV_BITS];
	e->pre = 0;
	if( !evs )
		e->rem = O6_BIG;
	else
	{
		/* samples k >= 1 with the same table index and evc + k*evs < eve */
		UINT32 lim = (((UINT32)next >> ENV_BITS) + 1 << ENV_BITS) - 1;
		if( (UINT32)eve - 1 < lim ) lim = (UINT32)eve - 1;
		e->rem = (int)((lim - (UINT32)evc) / (UINT32)evs);
	}
}

/* Samples for which the LFO value of counter cnt (already incremented for
 * the first of them) stays the same: the table index advances by less than
 * one entry per sample at these rates; following entries with the same value
 * are included (searched up to 32 entries). */
static int o6_lfo_run( const INT32 *table, UINT32 cnt, UINT32 incr )
{
	int const idx = cnt >> AMS_SHIFT;
	INT32 const v = table[idx];
	UINT32 L = 1, d;
	if( !incr ) return O6_BIG;
	while( L < 32 && idx + (int)L < AMS_ENT && table[idx + L] == v ) L++;
	if( idx + (int)L >= AMS_ENT )
		L = AMS_ENT - idx;          /* stop at the wrap */
	/* samples until the index reaches idx + L */
	d = ((UINT32)L << AMS_SHIFT) - (cnt & ((1u << AMS_SHIFT) - 1));
	return (int)((d - 1) / incr) + 1;
}

#define O6_OUT( w, cnt, env ) (w)[((cnt)/(0x1000000/SIN_ENT))&(SIN_ENT-1)][env]

/* One melodic channel for n samples, adding into acc. ac/vc: LFO counters
 * before the first sample. */
static void o6_channel( OPL_CH *CH, int n, INT32 *acc, UINT32 ac, UINT32 vc, int bd )
{
	OPL_SLOT *const S1 = &CH->SLOT[SLOT1];
	OPL_SLOT *const S2 = &CH->SLOT[SLOT2];
	INT32 *const *const w1 = S1->wavetable;
	INT32 *const *const w2 = S2->wavetable;
	UINT32 c1 = S1->Cnt, c2 = S2->Cnt;
	INT32 o0 = CH->op1_out[0], o1 = CH->op1_out[1];
	int const fb = CH->FB, con = bd ? 0 : CH->CON;  /* BD: slot 1 always modulates */
	int const g = bd ? 2 : 1;                        /* BD: slot 2 output x2 */
	int const am1 = S1->ams != 0, am2 = S2->ams != 0;
	int const vb1 = S1->vib != 0, vb2 = S2->vib != 0;
	UINT32 const ai = (UINT32)amsIncr, vi = (UINT32)vibIncr;
	o6_env e1, e2;
	int arem = O6_BIG, vrem = O6_BIG, j = 0;
	INT32 amsv = 0, vibv = VIB_RATE;

	ac += ai; vc += vi;               /* counters of the first sample */
	if( am1 || am2 ) { amsv = ams_table[ac>>AMS_SHIFT]; arem = o6_lfo_run( ams_table, ac, ai ); }
	if( vb1 || vb2 ) { vibv = vib_table[vc>>VIB_SHIFT]; vrem = o6_lfo_run( vib_table, vc, vi ); }
	o6_env_calc( S1, &e1 );
	o6_env_calc( S2, &e2 );

	for( ;; )
	{
		int r = n - j, k;
		UINT32 env1, env2, st1, st2;
		INT32 *out = acc + j;
		if( e1.rem < r ) r = e1.rem;
		if( e2.rem < r ) r = e2.rem;
		if( arem < r ) r = arem;
		if( vrem < r ) r = vrem;

		env1 = e1.base + (am1 ? amsv : 0);
		env2 = e2.base + (am2 ? amsv : 0);
		st1 = vb1 ? (S1->Incr*vibv/VIB_RATE) : S1->Incr;
		st2 = vb2 ? (S2->Incr*vibv/VIB_RATE) : S2->Incr;

		if( env1 < EG_ENT-1 )
		{
			if( env2 < EG_ENT-1 )
			{
				if( con )
				{
					if( fb )
						for( k = r; k; --k )
						{
							INT32 f = (o0+o1)>>fb;
							o1 = o0;
							c1 += st1;
							o0 = O6_OUT( w1, c1+f, env1 );
							c2 += st2;
							*out++ += o0 + O6_OUT( w2, c2, env2 );
						}
					else
						for( k = r; k; --k )
						{
							c1 += st1;
							c2 += st2;
							*out++ += O6_OUT( w1, c1, env1 ) + O6_OUT( w2, c2, env2 );
						}
				}
				else
				{
					if( fb )
						for( k = r; k; --k )
						{
							INT32 f = (o0+o1)>>fb;
							o1 = o0;
							c1 += st1;
							o0 = O6_OUT( w1, c1+f, env1 );
							c2 += st2;
							*out++ += O6_OUT( w2, c2+o0, env2 )*g;
						}
					else
						for( k = r; k; --k )
						{
							INT32 m;
							c1 += st1;
							m = O6_OUT( w1, c1, env1 );
							c2 += st2;
							*out++ += O6_OUT( w2, c2+m, env2 )*g;
						}
				}
			}
			else
			{
				/* slot 2 silent: slot 1 still runs (output only if CON) */
				if( fb )
				{
					if( con )
						for( k = r; k; --k )
						{
							INT32 f = (o0+o1)>>fb;
							o1 = o0;
							c1 += st1;
							*out++ += o0 = O6_OUT( w1, c1+f, env1 );
						}
					else
						for( k = r; k; --k )
						{
							INT32 f = (o0+o1)>>fb;
							o1 = o0;
							c1 += st1;
							o0 = O6_OUT( w1, c1+f, env1 );
						}
				}
				else
				{
					if( con )
						for( k = r; k; --k )
						{
							c1 += st1;
							*out++ += O6_OUT( w1, c1, env1 );
						}
					else
						c1 += st1 * (UINT32)r;
				}
			}
		}
		else
		{
			/* slot 1 silent: its phase stays, its history shifts in zeros,
			 * slot 2 is not modulated */
			o1 = r == 1 ? o0 : 0;
			o0 = 0;
			if( env2 < EG_ENT-1 )
				for( k = r; k; --k )
				{
					c2 += st2;
					*out++ += O6_OUT( w2, c2, env2 )*g;
				}
		}

		j += r;

		/* envelopes */
		if( e1.pre ) e1.rem = 0;
		else { S1->evc += r * S1->evs; e1.rem -= r; }
		if( e2.pre ) e2.rem = 0;
		else { S2->evc += r * S2->evs; e2.rem -= r; }
		if( j >= n )
			break;
		if( !e1.rem ) o6_env_calc( S1, &e1 );
		if( !e2.rem ) o6_env_calc( S2, &e2 );

		/* LFO */
		if( am1 || am2 )
		{
			ac += ai * (UINT32)r;
			arem -= r;
			if( !arem ) { amsv = ams_table[ac>>AMS_SHIFT]; arem = o6_lfo_run( ams_table, ac, ai ); }
		}
		if( vb1 || vb2 )
		{
			vc += vi * (UINT32)r;
			vrem -= r;
			if( !vrem ) { vibv = vib_table[vc>>VIB_SHIFT]; vrem = o6_lfo_run( vib_table, vc, vi ); }
		}
	}

	S1->Cnt = c1; S2->Cnt = c2;
	CH->op1_out[0] = o0; CH->op1_out[1] = o1;
}

/* Rhythm channels 7 and 8 (SD, TAM, TOP-CY, HH) for n samples, as the second
 * half of OPL_CALC_RH. wn: white noise of each sample (one rand() per
 * sample, drawn in order by the caller). */
static void o6_rhythm78( OPL_CH *CH, int n, INT32 *acc, UINT32 ac, UINT32 vc, const INT32 *wn )
{
	OPL_SLOT *const hh = SLOT7_1, *const sd = SLOT7_2, *const tam = SLOT8_1, *const top = SLOT8_2;
	INT32 *const *const whh = hh->wavetable;
	INT32 *const *const wsd = sd->wavetable;
	INT32 *const *const wtam = tam->wavetable;
	INT32 *const *const wtop = top->wavetable;
	UINT32 chh = hh->Cnt, csd = sd->Cnt, ctam = tam->Cnt, ctop = top->Cnt;
	UINT32 const ai = (UINT32)amsIncr, vi = (UINT32)vibIncr;
	int const anyam = hh->ams || sd->ams || tam->ams || top->ams;
	int const anyvb = hh->vib || sd->vib || tam->vib || top->vib;
	o6_env ehh, esd, etam, etop;
	int arem = O6_BIG, vrem = O6_BIG, j = 0;
	INT32 amsv = 0, vibv = VIB_RATE;

	ac += ai; vc += vi;
	if( anyam ) { amsv = ams_table[ac>>AMS_SHIFT]; arem = o6_lfo_run( ams_table, ac, ai ); }
	if( anyvb ) { vibv = vib_table[vc>>VIB_SHIFT]; vrem = o6_lfo_run( vib_table, vc, vi ); }
	/* OPL_CALC_RH order: SD (SLOT7_2), TAM, TOP, HH (SLOT7_1) */
	o6_env_calc( sd, &esd );
	o6_env_calc( tam, &etam );
	o6_env_calc( top, &etop );
	o6_env_calc( hh, &ehh );

	for( ;; )
	{
		int r = n - j, k;
		UINT32 bsd, btam, btop, bhh, shh, ssd, stam, stop;
		INT32 *out = acc + j;
		const INT32 *w = wn + j;
		if( esd.rem < r ) r = esd.rem;
		if( etam.rem < r ) r = etam.rem;
		if( etop.rem < r ) r = etop.rem;
		if( ehh.rem < r ) r = ehh.rem;
		if( arem < r ) r = arem;
		if( vrem < r ) r = vrem;

		bsd  = esd.base  + (sd->ams  ? amsv : 0);
		btam = etam.base + (tam->ams ? amsv : 0);
		btop = etop.base + (top->ams ? amsv : 0);
		bhh  = ehh.base  + (hh->ams  ? amsv : 0);
		shh  = hh->vib  ? (2*hh->Incr*vibv/VIB_RATE) : 2*hh->Incr;
		ssd  = sd->vib  ? ((CH[7].fc*8)*vibv/VIB_RATE) : (CH[7].fc*8);
		stam = tam->vib ? (tam->Incr*vibv/VIB_RATE) : tam->Incr;
		stop = top->vib ? ((CH[8].fc*48)*vibv/VIB_RATE) : (CH[8].fc*48);

		for( k = r; k; --k )
		{
			INT32 const noise = *w++;
			UINT32 const env_sd = bsd + noise, env_hh = bhh + noise;
			INT32 tone8, v = 0;
			chh += shh; csd += ssd; ctam += stam; ctop += stop;
			tone8 = O6_OUT( wtop, ctop, noise );
			if( env_sd < EG_ENT-1 ) v += O6_OUT( whh, chh, env_sd )*8;
			if( btam < EG_ENT-1 )   v += O6_OUT( wtam, ctam, btam )*2;
			if( btop < EG_ENT-1 )   v += O6_OUT( wsd, csd+tone8, btop )*2;
			if( env_hh < EG_ENT-1 ) v += O6_OUT( wsd, csd+tone8, env_hh )*2;
			*out++ += v;
		}

		j += r;
		if( esd.pre ) esd.rem = 0;   else { sd->evc  += r * sd->evs;  esd.rem -= r; }
		if( etam.pre ) etam.rem = 0; else { tam->evc += r * tam->evs; etam.rem -= r; }
		if( etop.pre ) etop.rem = 0; else { top->evc += r * top->evs; etop.rem -= r; }
		if( ehh.pre ) ehh.rem = 0;   else { hh->evc  += r * hh->evs;  ehh.rem -= r; }
		if( j >= n )
			break;
		if( !esd.rem ) o6_env_calc( sd, &esd );
		if( !etam.rem ) o6_env_calc( tam, &etam );
		if( !etop.rem ) o6_env_calc( top, &etop );
		if( !ehh.rem ) o6_env_calc( hh, &ehh );
		if( anyam )
		{
			ac += ai * (UINT32)r; arem -= r;
			if( !arem ) { amsv = ams_table[ac>>AMS_SHIFT]; arem = o6_lfo_run( ams_table, ac, ai ); }
		}
		if( anyvb )
		{
			vc += vi * (UINT32)r; vrem -= r;
			if( !vrem ) { vibv = vib_table[vc>>VIB_SHIFT]; vrem = o6_lfo_run( vib_table, vc, vi ); }
		}
	}
	hh->Cnt = chh; sd->Cnt = csd; tam->Cnt = ctam; top->Cnt = ctop;
}

static INT32 o6_acc [O6_BLK];
static INT32 o6_noise [O6_BLK];

void opl060_update( FM_OPL *OPL, INT16 *buffer, int length )
{
	OPLSAMPLE *buf = buffer;
	UINT32 amsCnt = OPL->amsCnt;
	UINT32 vibCnt = OPL->vibCnt;
	UINT8 rhythm = OPL->rhythm&0x20;
	OPL_CH *CH, *R_CH;
	int done = 0;

	if( (void *)OPL != cur_chip ){
		cur_chip = (void *)OPL;
		/* channel pointers */
		S_CH = OPL->P_CH;
		E_CH = &S_CH[9];
		/* rhythm slot */
		SLOT7_1 = &S_CH[7].SLOT[SLOT1];
		SLOT7_2 = &S_CH[7].SLOT[SLOT2];
		SLOT8_1 = &S_CH[8].SLOT[SLOT1];
		SLOT8_2 = &S_CH[8].SLOT[SLOT2];
		/* LFO state */
		amsIncr = OPL->amsIncr;
		vibIncr = OPL->vibIncr;
		ams_table = OPL->ams_table;
		vib_table = OPL->vib_table;
	}
	R_CH = rhythm ? &S_CH[6] : E_CH;

	while( done < length )
	{
		int n = length - done, i;
		if( n > O6_BLK ) n = O6_BLK;
		memset( o6_acc, 0, n * sizeof o6_acc[0] );

		for( CH = S_CH; CH < R_CH; CH++ )
		{
			/* a channel with both slots off and no feedback history has no
			 * output and no state change (OPL_OPT_IDLE condition) */
			if( CH->SLOT[0].evc==EG_OFF && !CH->SLOT[0].evs && CH->SLOT[0].eve==EG_OFF+1 &&
			    CH->SLOT[1].evc==EG_OFF && !CH->SLOT[1].evs && CH->SLOT[1].eve==EG_OFF+1 &&
			    !CH->op1_out[0] && !CH->op1_out[1] )
				continue;
			o6_channel( CH, n, o6_acc, amsCnt, vibCnt, 0 );
		}

		if( rhythm )
		{
			/* OPL_CALC_RH: one rand() per sample, BD as a modulated channel,
			 * then SD/TAM/TOP-CY/HH */
			for( i = 0; i < n; i++ )
			{
	#ifdef OPL_OPT_NOISE
				o6_noise[i] = (rand()&1)<<8;
	#else
				o6_noise[i] = (rand()&1)*(WHITE_NOISE_db/EG_STEP);
	#endif
			}
			o6_channel( &S_CH[6], n, o6_acc, amsCnt, vibCnt, 1 );
			o6_rhythm78( S_CH, n, o6_acc, amsCnt, vibCnt, o6_noise );
		}
		if( length - done == n )
		{
			/* globals left as the original leaves them */
			ams = ams_table[(amsCnt + (UINT32)amsIncr * (UINT32)n)>>AMS_SHIFT];
			vib = vib_table[(vibCnt + (UINT32)vibIncr * (UINT32)n)>>VIB_SHIFT];
		}

		for( i = 0; i < n; i++ )
		{
			int data = Limit( o6_acc[i], OPL_MAXOUT, OPL_MINOUT );
			buf[done + i] = data >> OPL_OUTSB;
		}

		amsCnt += (UINT32)amsIncr * (UINT32)n;
		vibCnt += (UINT32)vibIncr * (UINT32)n;
		done += n;
	}

	OPL->amsCnt = amsCnt;
	OPL->vibCnt = vibCnt;
}
