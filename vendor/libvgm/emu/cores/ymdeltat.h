#ifndef __YMDELTAT_H__
#define __YMDELTAT_H__

#include "../../stdtype.h"
#include "../logging.h"

#define YM_DELTAT_SHIFT    (16)

#define YM_DELTAT_EMULATION_MODE_NORMAL	0
#define YM_DELTAT_EMULATION_MODE_YM2610	1


typedef void (*STATUS_CHANGE_HANDLER)(void *chip, UINT8 status_bits);


#ifdef NEO_PCM_ALIGN
#define NEO_DELTAT_ALIGN32 __attribute__((aligned(4)))
#else
#define NEO_DELTAT_ALIGN32
#endif
/* DELTA-T (adpcm type B) struct */
typedef struct deltat_adpcm_state {     /* AT: rearranged and tightened structure */
	DEV_LOGGER* logger NEO_DELTAT_ALIGN32;
	UINT8	*memory NEO_DELTAT_ALIGN32;
	INT32	*output_pointer NEO_DELTAT_ALIGN32;/* pointer of output pointers   */
	INT32	*pan NEO_DELTAT_ALIGN32;			/* pan : &output_pointer[pan]   */
	double	freqbase NEO_DELTAT_ALIGN32;
#if 0
	double	write_time NEO_DELTAT_ALIGN32;		/* Y8950: 10 cycles of main clock; YM2608: 20 cycles of main clock */
	double	read_time NEO_DELTAT_ALIGN32;		/* Y8950: 8 cycles of main clock;  YM2608: 18 cycles of main clock */
#endif
	UINT32	memory_size NEO_DELTAT_ALIGN32;
	UINT32	memory_mask NEO_DELTAT_ALIGN32;
	int		output_range NEO_DELTAT_ALIGN32;
	UINT32	address_mask NEO_DELTAT_ALIGN32;
	UINT32	now_addr NEO_DELTAT_ALIGN32;		/* current address      */
	UINT32	now_step NEO_DELTAT_ALIGN32;		/* current step         */
	UINT32	step NEO_DELTAT_ALIGN32;			/* step                 */
	UINT32	start NEO_DELTAT_ALIGN32;			/* start address        */
	UINT32	limit NEO_DELTAT_ALIGN32;			/* limit address        */
	UINT32	end NEO_DELTAT_ALIGN32;			/* end address          */
	UINT32	delta NEO_DELTAT_ALIGN32;			/* delta scale          */
	INT32	volume NEO_DELTAT_ALIGN32;			/* current volume       */
	INT32	acc NEO_DELTAT_ALIGN32;			/* shift Measurement value*/
	INT32	adpcmd NEO_DELTAT_ALIGN32;			/* next Forecast        */
	INT32	adpcml NEO_DELTAT_ALIGN32;			/* current value        */
	INT32	prev_acc NEO_DELTAT_ALIGN32;		/* leveling value       */
	UINT8	now_data;		/* current rom data     */
	UINT8	CPU_data;		/* current data from reg 08 */
	UINT8	portstate;		/* port status          */
	UINT8	control2;		/* control reg: SAMPLE, DA/AD, RAM TYPE (x8bit / x1bit), ROM/RAM */
	UINT8	portshift_base;	/* address bits shift-left:
							** 8 for YM2610,
							** 5 for Y8950 and YM2608 */
	UINT8	now_portshift;	/* current address bits shift-left */

	UINT8	memread;		/* needed for reading/writing external memory */

	/* handlers and parameters for the status flags support */
	STATUS_CHANGE_HANDLER	status_set_handler NEO_DELTAT_ALIGN32;
	STATUS_CHANGE_HANDLER	status_reset_handler NEO_DELTAT_ALIGN32;

	/* note that different chips have these flags on different
	** bits of the status register
	*/
	void *	status_change_which_chip NEO_DELTAT_ALIGN32;	/* this chip id */
	UINT8	status_change_EOS_bit;		/* 1 on End Of Sample (record/playback/cycle time of AD/DA converting has passed)*/
	UINT8	status_change_BRDY_bit;		/* 1 after recording 2 datas (2x4bits) or after reading/writing 1 data */
	UINT8	status_change_ZERO_bit;		/* 1 if silence lasts for more than 290 miliseconds on ADPCM recording */

	/* neither Y8950 nor YM2608 can generate IRQ when PCMBSY bit changes, so instead of above,
	** the statusflag gets ORed with PCM_BSY (below) (on each read of statusflag of Y8950 and YM2608)
	*/
	UINT8	PCM_BSY;		/* 1 when ADPCM is playing; Y8950/YM2608 only */

	UINT8	reg[16];		/* adpcm registers      */
	UINT8	emulation_mode;	/* which chip we're emulating */
}YM_DELTAT;

//void YM_DELTAT_BRDY_callback(YM_DELTAT *DELTAT);

UINT8 YM_DELTAT_ADPCM_Read(YM_DELTAT *DELTAT);
void YM_DELTAT_ADPCM_Write(YM_DELTAT *DELTAT,int r,int v);
void YM_DELTAT_ADPCM_Init(YM_DELTAT *DELTAT,int emulation_mode,int portshift,INT32* output_ptr,int output_range);
void YM_DELTAT_ADPCM_Reset(YM_DELTAT *DELTAT,int pan);
void YM_DELTAT_ADPCM_CALC(YM_DELTAT *DELTAT);

void YM_DELTAT_calc_mem_mask(YM_DELTAT* DELTAT);

#endif	// __YMDELTAT_H__
