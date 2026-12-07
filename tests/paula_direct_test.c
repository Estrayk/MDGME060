/* Production forced low-level backend with a host AHI/Exec model. MIT. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <stdarg.h>
#define MD_DIRECT_HOST_TEST
#include "audio_queue.h"
typedef uintptr_t ULONG;typedef long LONG;typedef ULONG(*HOOKFUNC)(void);
struct Task{int x;};struct Hook{HOOKFUNC h_Entry;void*h_Data;};
struct AHISoundMessage{unsigned short ahism_Channel;};
struct AHISampleInfo{ULONG ahisi_Type;void*ahisi_Address;ULONG ahisi_Length;};
struct AHIAudioCtrl{struct Hook*hook;struct AHISampleInfo sample[4];};
struct Audio{short*buffer[2];unsigned char*plane[2][2];int active[2][2];ULONG bytes,rate,volume;void*direct;int direct_planar;};
enum{TAG_DONE=0,AHIA_AudioID=1,AHIA_MixFreq,AHIA_Channels,AHIA_Sounds,AHIA_SoundFunc,AHIST_M16S,AHIST_DYNAMICSAMPLE,AHIC_Play,AHISF_IMM,AHIP_BeginChannel,AHIP_LoopFreq,AHIP_LoopSound,AHIP_LoopOffset,AHIP_LoopLength,AHIP_EndChannel};
#define AHI_NOSOUND 65535
#define MEMF_PUBLIC 1
#define MEMF_CLEAR 2
#define TRUE 1
#define FALSE 0
#define SIGBREAKF_CTRL_C 4096
static int allocs,signals,stops,disabled,fail_alloc,attempts,fail_signal,fail_load=-1,fail_start,stop_key;
static unsigned last_sound[2],next_sound[2],last_length[2],calls;
static ULONG expected_gain=65536;
static struct Task owner;static struct AHIAudioCtrl*live;
static void ck(int b,const char*s){if(!b){fprintf(stderr,"FAIL forced AHI: %s\n",s);exit(1);}}
static void*AllocMem(size_t n,unsigned f){(void)f;if(++attempts==fail_alloc)return NULL;void*p=calloc(1,n);if(p)allocs++;return p;}
static void FreeMem(void*p,size_t n){(void)n;if(p){free(p);allocs--;}}
static struct Task*FindTask(void*p){(void)p;return &owner;}
static LONG AllocSignal(int n){(void)n;if(fail_signal)return -1;signals++;return 8;}
static void FreeSignal(LONG n){(void)n;signals--;}
static void SetSignal(ULONG a,ULONG b){(void)a;(void)b;}
static void Signal(struct Task*t,ULONG m){ck(t==&owner&&m==256,"owner signal");}
static void Disable(void){disabled++;}static void Enable(void){disabled--;}
static int keyboard_stop(void){return stop_key;}static ULONG keyboard_signal(void){return 0;}
static struct AHIAudioCtrl*AHI_AllocAudio(ULONG tag,...){va_list ap;ULONG channels=0,sounds=0;struct Hook*h=0;va_start(ap,tag);while(tag){ULONG v=(tag==AHIA_Channels||tag==AHIA_Sounds)?(ULONG)va_arg(ap,int):va_arg(ap,ULONG);if(tag==AHIA_Channels)channels=v;if(tag==AHIA_Sounds)sounds=v;if(tag==AHIA_SoundFunc)h=(struct Hook*)v;tag=va_arg(ap,int);}va_end(ap);ck(channels==2&&sounds==4&&h,"two voices four sounds");live=AllocMem(sizeof(*live),0);if(live)live->hook=h;return live;}
static int AHI_LoadSound(ULONG id,ULONG type,struct AHISampleInfo*s,struct AHIAudioCtrl*c){ck(id<4&&type==AHIST_DYNAMICSAMPLE&&s->ahisi_Type==AHIST_M16S,"dynamic mono16");if((int)id==fail_load)return 1;c->sample[id]=*s;return 0;}
static int AHI_ControlAudio(struct AHIAudioCtrl*c,ULONG tag,...){va_list ap;va_start(ap,tag);int on=va_arg(ap,int);va_end(ap);ck(c==live&&tag==AHIC_Play,"control play");if(on&&fail_start)return 1;if(!on)stops++;return 0;}
static void AHI_FreeAudio(struct AHIAudioCtrl*c){FreeMem(c,sizeof(*c));live=0;}
static void AHI_SetSound(ULONG side,ULONG sound,ULONG offset,ULONG len,struct AHIAudioCtrl*c,ULONG flags){ck(side<2&&c==live&&!offset,"set sound bounds");if(flags&AHISF_IMM){last_sound[side]=sound;last_length[side]=len;}else next_sound[side]=sound;calls++;}
static void AHI_SetFreq(ULONG side,ULONG rate,struct AHIAudioCtrl*c,ULONG flags){ck(side<2&&rate==22050&&c==live&&flags==AHISF_IMM,"frequency");}
static void AHI_SetVol(ULONG side,ULONG vol,ULONG pan,struct AHIAudioCtrl*c,ULONG flags){ck(side<2&&vol==expected_gain&&pan==(side?65536:0)&&c==live&&flags==AHISF_IMM,"LR volume/pan");}
static void AHI_Play(struct AHIAudioCtrl*c,ULONG tag,...){va_list ap;ULONG side=0,sound=0;ck(c==live,"play ctrl");va_start(ap,tag);while(tag){ULONG v=(tag==AHIP_LoopFreq||tag==AHIP_LoopLength)?va_arg(ap,ULONG):(ULONG)va_arg(ap,int);if(tag==AHIP_EndChannel)ck(v==0,"EndChannel reserved data zero");if(tag==AHIP_BeginChannel)side=v;if(tag==AHIP_LoopSound)sound=v;tag=va_arg(ap,ULONG);}va_end(ap);ck(side<2&&sound<4,"queued sample");next_sound[side]=sound;}
ULONG md_ahi_planar_sound_entry(void){return 0;}
static ULONG Wait(ULONG mask);
#include "audio_direct_planar.h"
struct DirectAudio {struct AHIAudioCtrl*ctrl;};
#include "audio_direct_volume.h"
static void boundary(unsigned side){struct AHISoundMessage msg;msg.ahism_Channel=side;md_ahi_planar_sound_callback(live->hook,live,&msg);}
static unsigned wait_side;
static ULONG Wait(ULONG mask){boundary(wait_side++&1);return mask&256;}
static void init(struct Audio*a){unsigned i,s;memset(a,0,sizeof(*a));a->bytes=32;a->rate=22050;a->volume=65536;expected_gain=65536;for(i=0;i<2;i++){a->buffer[i]=calloc(16,2);for(s=0;s<2;s++)a->plane[i][s]=calloc(8,2);}}
static void release(struct Audio*a){unsigned i,s;planar_direct_close(a);for(i=0;i<2;i++){free(a->buffer[i]);for(s=0;s<2;s++)free(a->plane[i][s]);}ck(!allocs&&!signals&&!disabled&&!live,"complete cleanup");}
int main(void){struct Audio a;unsigned i,n;init(&a);ck(planar_direct_open(&a,123,22050),"open");
for(i=0;i<8;i++){a.buffer[0][2*i]=1234;a.buffer[0][2*i+1]=-2345;}ck(planar_direct_send(&a,0,8),"first send");ck(last_sound[0]==0&&last_sound[1]==1,"separate LR sound ids");for(i=0;i<8;i++)ck(((short*)a.plane[0][0])[i]==1234&&((short*)a.plane[0][1])[i]==-2345,"exact LR PCM");ck(!planar_direct_send(&a,0,8),"no playing buffer overwrite");ck(planar_direct_send(&a,1,8),"early second buffer");boundary(1);boundary(0);ck(next_sound[0]==2&&next_sound[1]==3,"independent pending sound ids");boundary(0);ck(((struct PlanarDirectAudio*)a.direct)->queue[1].busy[0],"left callback cannot free right buffer");stop_key=1;ck(!planar_direct_wait(&a,0),"stop while right busy");stop_key=0;boundary(1);ck(planar_direct_wait(&a,0)==1,"wait both lanes");
for(n=0;n<1000;n++){int slot=n&1;ck(planar_direct_send(&a,slot,8),"continuous submit");boundary(n&1);boundary((n&1)^1);ck(planar_direct_wait(&a,slot^1)==1,"continuous ownership");}boundary(0);boundary(1);a.volume=expected_gain=16384;audio_direct_volume(&a);ck(planar_direct_send(&a,0,8),"volume after underrun restart");boundary(0);boundary(1);release(&a);ck(stops==1,"stop control once");
for(i=1;i<=2;i++){init(&a);attempts=0;fail_alloc=i;ck(!planar_direct_open(&a,123,22050),"allocation failure");release(&a);fail_alloc=0;}
init(&a);fail_signal=1;ck(!planar_direct_open(&a,123,22050),"signal failure");release(&a);fail_signal=0;
for(i=0;i<4;i++){init(&a);fail_load=i;ck(!planar_direct_open(&a,123,22050),"load failure");release(&a);}fail_load=-1;
init(&a);ck(planar_direct_open(&a,123,22050),"start failure open");fail_start=1;ck(!planar_direct_send(&a,0,8),"start failure");release(&a);fail_start=0;
puts("PASS forced low-level AHI: exact LR, independent callbacks,1000 buffers, wait/stop, ownership and failure cleanup");}
