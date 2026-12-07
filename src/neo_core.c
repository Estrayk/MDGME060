/* Glue MIT; included FM core GPL-2.0+, EMU2149 retains upstream notices. */
#define SNDDEV_SELECT
#define SNDDEV_YM2610
#include "../vendor/libvgm/emu/cores/fmopn.c"
#include "../vendor/libvgm/emu/cores/ayintf.h"
#include "../vendor/libvgm/emu/cores/emu2149_private.h"
#include "neo_core.h"
typedef struct {YM2610*fm;EPSG*ssg;UINT64 fmweight,ssgweight,divisor;
#ifdef NEO_DIV_SHIFT
unsigned mix_shift;
#endif
} NeoCore;
#ifdef NEO_DATA_ALIGN
#include <stddef.h>
_Static_assert(offsetof(FM_SLOT,phase)%4==0 && offsetof(FM_SLOT,volume)%4==0 && sizeof(FM_SLOT)%4==0,"aligned operators");
_Static_assert(offsetof(FM_CH,op1_out)%4==0 && offsetof(FM_CH,block_fnum)%4==0 && sizeof(FM_CH)%4==0,"aligned channels");
#endif
static void sclock(void*p,UINT32 c){EPSG_set_clock(p,c);}
static void swrite(void*p,UINT8 a,UINT8 d){EPSG_writeIO(p,a,d);}
static UINT8 sread(void*p,UINT8 a){return EPSG_readIO(p,a);}
static void sreset(void*p){EPSG_reset(p);}
void neo_core_close(void*p){NeoCore*c=p;if(!c)return;if(c->fm)ym2610_shutdown(c->fm);if(c->ssg)EPSG_delete(c->ssg);free(c);}
static unsigned padded(unsigned n){unsigned p=1;while(p<n)p<<=1;return p;}
void* neo_core_open(unsigned clock,unsigned rate,unsigned a,unsigned b){NeoCore*c=calloc(1,sizeof(*c));if(!c)return NULL;
c->ssg=EPSG_new(clock/4,rate);c->fm=ym2610_init(NULL,clock,rate,NULL,NULL);if(!c->ssg||!c->fm){neo_core_close(c);return NULL;}
EPSG_setVolumeMode(c->ssg,1);EPSG_setFlags(c->ssg,YM2149_PIN26_HIGH);
ssg_callbacks cb={sclock,swrite,sread,sreset};ym2610_link_ssg(c->fm,&cb,c->ssg);
if(a){unsigned n=padded(a);c->fm->pcmbuf=malloc(n);if(!c->fm->pcmbuf){neo_core_close(c);return NULL;}c->fm->pcm_size=n;}
if(b){unsigned n=padded(b);c->fm->deltaT.memory=malloc(n);if(!c->fm->deltaT.memory){neo_core_close(c);return NULL;}c->fm->deltaT.memory_size=n;YM_DELTAT_calc_mem_mask(&c->fm->deltaT);}
neo_core_gain(c,128,128,65536);neo_core_reset(c);return c;}
void neo_core_reset(void*p){NeoCore*c=p;ym2610_reset_chip(c->fm);if(c->fm->pcmbuf)memset(c->fm->pcmbuf,255,c->fm->pcm_size);if(c->fm->deltaT.memory)memset(c->fm->deltaT.memory,255,c->fm->deltaT.memory_size);}
void neo_core_write(void*p,unsigned port,unsigned reg,unsigned data){NeoCore*c=p;ym2610_write(c->fm,port*2,reg);ym2610_write(c->fm,port*2+1,data);}
void neo_core_rom(void*p,unsigned bank,unsigned off,unsigned len,const unsigned char*d){NeoCore*c=p;if(bank)ym2610_write_pcmromb(c->fm,off,len,d);else ym2610_write_pcmroma(c->fm,off,len,d);}
static UINT64 neo_gcd(UINT64 a,UINT64 b){while(b){UINT64 t=a%b;a=b;b=t;}return a;}
void neo_core_gain(void*p,unsigned fm,unsigned ssg,unsigned gain){NeoCore*c=p;UINT64 a=(UINT64)fm*gain,b=(UINT64)ssg*gain,den=(UINT64)256*65536;UINT64 g=neo_gcd(neo_gcd(a,b),den);c->fmweight=a/g;c->ssgweight=b/g;c->divisor=den/g;
#ifdef NEO_DIV_SHIFT
/* gcd with 2^24 is also a power of two, so divisor is exactly 2^k. */
UINT64 divisor=c->divisor;c->mix_shift=0;while(divisor>1){divisor>>=1;c->mix_shift++;}
#endif
}
static INT32 neo_mix_gain(INT32 fm,INT32 ssg,NeoCore*c){
INT64 v=((INT64)fm*(INT64)c->fmweight+(INT64)ssg*(INT64)c->ssgweight);
#ifdef NEO_DIV_SHIFT
/* Original signed division truncates toward zero. The positive correction
 * is only applied to negative values and cannot overflow INT64. Preserve
 * the original 64-bit numerator and final signed32 saturation. */
if(v<0)v+=(INT64)c->divisor-1;
v>>=c->mix_shift;
#else
v/=(INT64)c->divisor;
#endif
return v>2147483647?2147483647:v<(-2147483647-1)?(-2147483647-1):(INT32)v;
}
#ifdef NEO_MIX_FAST
/* Exact FM + 3*SSG with signed32 saturation. EMU2149 stereo sum is
   bounded to three signed16 contributions. Retain generic fallback for
   any future producer that violates this bound. */
static INT32 neo_mix_three(INT32 fm,INT32 ssg,NeoCore*c){
if((UINT32)ssg+98304U>196608U)return neo_mix_gain(fm,ssg,c);
INT32 triple=ssg*3;
if(triple>0 && fm>2147483647-triple)return 2147483647;
if(triple<0 && fm<(-2147483647-1)-triple)return (-2147483647-1);
return fm+triple;
}
#endif
void neo_core_render(void*p,unsigned n,int*l,int*r){NeoCore*c=p;DEV_SMPL*buf[]={l,r};DEV_SMPL sl[256],sr[256];DEV_SMPL*s[]={sl,sr};ym2610_update_one(c->fm,n,buf);EPSG_calc_stereo(c->ssg,n,s);if(c->fmweight==1&&c->ssgweight==1&&c->divisor==2){for(unsigned i=0;i<n;i++){l[i]=(l[i]+sl[i])/2;r[i]=(r[i]+sr[i])/2;}}
#ifdef NEO_MIX_FAST
else if(c->fmweight==1&&c->ssgweight==3&&c->divisor==1){
for(unsigned i=0;i<n;i++){l[i]=neo_mix_three(l[i],sl[i],c);r[i]=neo_mix_three(r[i],sr[i],c);}}
#endif
else if(c->fmweight==128&&c->ssgweight==131&&c->divisor==128){/* Common 2x global gain + SSG 131/128: exact bounded 32-bit arithmetic. */
for(unsigned i=0;i<n;i++){l[i]=(l[i]*128+sl[i]*131)/128;r[i]=(r[i]*128+sr[i]*131)/128;}}
else for(unsigned i=0;i<n;i++){l[i]=neo_mix_gain(l[i],sl[i],c);r[i]=neo_mix_gain(r[i],sr[i],c);}}


#ifdef NEO_VERIFY
/* Exhaust the operator attenuation/phase domain against the original mapping. */
int neo_verify_tables(void){unsigned e,i;init_tables();
for(e=0;e<2048;e++)for(i=0;i<SIN_LEN;i++){
unsigned p=(e<<3)+sin_tab[i];int want=p<TL_TAB_LEN?tl_tab[p]:0;
if(op_calc(i<<FREQ_SH,e,0)!=want || op_calc1(i<<FREQ_SH,e,0)!=want)return 0;
}return 1;}
#endif

#ifdef NEO_VERIFY
int neo_pcm_table_test(void){unsigned step,nib;Init_ADPCMATable();
for(step=0;step<49;step++)for(nib=0;nib<16;nib++){
int v=(2*(nib&7)+1)*steps[step]/8;v=(nib&8)?-v:v;
if(jedi_table[step*16+nib]!=v)return 0;
#ifdef NEO_PCM_TABLES
int next=step*16+step_inc[nib&7];if(next<0)next=0;if(next>48*16)next=48*16;
if(neo_next_step[step*16+nib]!=next)return 0;
#endif
}return 1;}
#endif
#ifdef NEO_PCM_ALIGN
_Static_assert(offsetof(ADPCM_CH,now_addr)%4==0 && offsetof(ADPCM_CH,adpcm_acc)%4==0 && offsetof(ADPCM_CH,pan)%4==0 && sizeof(ADPCM_CH)%4==0,"ADPCM-A alignment");
_Static_assert(offsetof(YM_DELTAT,now_addr)%4==0 && offsetof(YM_DELTAT,acc)%4==0 && offsetof(YM_DELTAT,pan)%4==0 && sizeof(YM_DELTAT)%4==0,"ADPCM-B alignment");
#endif

#ifdef NEO_VERIFY
int neo_mix_three_test(void){
#ifdef NEO_MIX_FAST
NeoCore c;unsigned i,j;UINT32 rng=1234567;c.fmweight=1;c.ssgweight=3;c.divisor=1;
#ifdef NEO_DIV_SHIFT
c.mix_shift=0;
#endif
const INT32 edges[]={(-2147483647-1),-2147483647,-98305,-98304,-1,0,1,98304,98305,2147483646,2147483647};
for(i=0;i<sizeof(edges)/sizeof(*edges);i++)for(j=0;j<sizeof(edges)/sizeof(*edges);j++)if(neo_mix_three(edges[i],edges[j],&c)!=neo_mix_gain(edges[i],edges[j],&c))return 0;
for(i=0;i<1000000;i++){rng^=rng<<13;rng^=rng>>17;rng^=rng<<5;INT32 fm=(INT32)rng;rng^=rng<<13;rng^=rng>>17;rng^=rng<<5;INT32 ssg=(INT32)(rng%196609)-98304;if(neo_mix_three(fm,ssg,&c)!=neo_mix_gain(fm,ssg,&c))return 0;}
#endif
return 1;}
#endif

/* Read-only GUI snapshot; called at the existing meter cadence. */
void neo_core_activity(const void*p,unsigned*first,unsigned*second){
const NeoCore*c=p;unsigned a=0,b=0,i,j;static const unsigned map[4]={1,2,4,5};
static const unsigned carriers[8]={8,8,8,8,12,14,14,15};
if(c){for(i=0;i<4;i++){const FM_CH*ch=&c->fm->CH[map[i]];
if(ch->Muted||(!c->fm->OPN.pan[map[i]*2]&&!c->fm->OPN.pan[map[i]*2+1]))continue;
for(j=0;j<4;j++)if((carriers[ch->ALGO&7]&(1U<<j))&&ch->SLOT[j].state!=EG_OFF&&ch->SLOT[j].vol_out<ENV_QUIET){a|=1U<<i;break;}}
for(i=0;i<3;i++){const EPSG*s=c->ssg;unsigned vol=(s->volume[i]&32)?s->voltbl[s->env_ptr]:s->voltbl[s->volume[i]&31];
if(!(s->mask&EPSG_MASK_CH(i))&&vol&&(!s->tmask[i]||!s->nmask[i]))a|=1U<<(i+4);}
for(i=0;i<6;i++)if(c->fm->adpcm[i].flag&&!c->fm->adpcm[i].Muted&&c->fm->adpcm[i].vol_mul)b|=1U<<i;
if((c->fm->deltaT.portstate&0x80)&&!c->fm->MuteDeltaT&&c->fm->deltaT.volume)b|=64;}
if(first)*first=a;if(second)*second=b;
}

#if defined(NEO_VERIFY) && defined(NEO_DIV_SHIFT)
#include <stdio.h>
static INT32 neo_n1_reference(INT32 fm,INT32 ssg,NeoCore*c){
INT64 v=((INT64)fm*(INT64)c->fmweight+(INT64)ssg*(INT64)c->ssgweight)/(INT64)c->divisor;
return v>2147483647?2147483647:v<(-2147483647-1)?(-2147483647-1):(INT32)v;
}
int neo_n1_test(void){
const INT32 edges[]={(-2147483647-1),-2147483647,-98305,-98304,-65537,-65536,-32769,-32768,-257,-256,-129,-128,-3,-2,-1,0,1,2,3,127,128,255,256,32767,32768,65535,65536,98304,98305,2147483646,2147483647};
const unsigned volumes[]={0,1,3,64,127,128,129,131,256,384,16384,32767};
UINT32 rng=1234567;unsigned byte,i,j,k,shifts=0;UINT64 count=0;NeoCore c;
for(byte=0;byte<256;byte++){
int mod=byte<=0xc0?(int)byte:byte==0xc1?-64:(int)byte-256;
unsigned gain=(unsigned)(pow(2.0,mod/32.0)*65536.0+0.5);
for(i=0;i<sizeof volumes/sizeof(*volumes);i++)for(j=0;j<sizeof volumes/sizeof(*volumes);j++){
neo_core_gain(&c,volumes[i],volumes[j],gain);
if(c.mix_shift>24 || c.divisor!=((UINT64)1<<c.mix_shift))return 0;
shifts|=1u<<c.mix_shift;
for(k=0;k<sizeof edges/sizeof(*edges);k++){
INT32 a=edges[k],b=edges[(k*7+byte)%31];
if(neo_mix_gain(a,b,&c)!=neo_n1_reference(a,b,&c))return 0;count++;
}
for(k=0;k<64;k++){
rng^=rng<<13;rng^=rng>>17;rng^=rng<<5;INT32 a=(INT32)rng;
rng^=rng<<13;rng^=rng>>17;rng^=rng<<5;INT32 b=(INT32)rng;
if(neo_mix_gain(a,b,&c)!=neo_n1_reference(a,b,&c))return 0;count++;
}
}}
/* Exercise every possible shift, including INT64_MIN-like signed wrap cases,
 * all remainder boundaries and final int32 saturation. */
for(i=0;i<=24;i++){
c.fmweight=1;c.ssgweight=1;c.divisor=(UINT64)1<<i;c.mix_shift=i;
for(j=0;j<sizeof edges/sizeof(*edges);j++)for(k=0;k<sizeof edges/sizeof(*edges);k++){
if(neo_mix_gain(edges[j],edges[k],&c)!=neo_n1_reference(edges[j],edges[k],&c))return 0;count++;
}}
printf("PASS N1: %llu mixer cases, 256 VGM gain bytes, shifts 0..24, sign/rounding/saturation\n",(unsigned long long)count);
return 1;
}
#endif
