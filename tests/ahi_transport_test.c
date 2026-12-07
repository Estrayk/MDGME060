/* Exercise production audio.c against panning and fixed-side AHI models. */
#include "audio.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static int allocations,opened,sends,fail_at,attempts;
static int stereo_mode;
static int deferred, aborts;
int audio_mode_stereo(void){return stereo_mode;}
static struct AHIRequest *sent[4];
static void check(int good,const char *message)
{if(!good){fprintf(stderr,"FAIL: %s\n",message);exit(1);}}
static void *allocate(size_t n)
{void *p;if(++attempts==fail_at)return NULL;p=calloc(1,n);if(p)++allocations;return p;}
static void release(void *p){if(p){--allocations;free(p);}}
struct MsgPort *CreateMsgPort(void){struct MsgPort *p=allocate(sizeof(*p));if(p)p->mp_SigBit=8;return p;}
void DeleteMsgPort(struct MsgPort *p){release(p);}
void *CreateIORequest(struct MsgPort *p,size_t n){(void)p;return allocate(n);}
void DeleteIORequest(struct IORequest *p){release(p);}
void *AllocMem(ULONG n,unsigned flags){(void)flags;return allocate(n);}
void FreeMem(void *p,ULONG n){(void)n;release(p);}
int OpenDevice(const char *name,unsigned unit,struct IORequest *p,unsigned flags)
{(void)name;(void)unit;(void)p;(void)flags;++opened;return 0;}
void CloseDevice(struct IORequest *p){(void)p;--opened;}
void CopyMem(const void *a,void *b,size_t n){memcpy(b,a,n);}
void SendIO(struct IORequest *p){check(sends<4,"request count");sent[sends++]=(struct AHIRequest *)p;}
int CheckIO(struct IORequest *p){(void)p;return !deferred;}
void WaitIO(struct IORequest *p){(void)p;if(deferred)check(aborts==sends,"abort ALL linked requests before waiting");}
void AbortIO(struct IORequest *p){(void)p;++aborts;}
ULONG Wait(ULONG signals){(void)signals;return 0;}
int keyboard_stop(void){return 0;}
ULONG keyboard_signal(void){return 0;}

static void check_render(int panning,int stage,int bits)
{
    int voice,n;
    for(n=0;n<8;++n) {
        long output[2]={0,0};
        for(voice=0;voice<2;++voice) {
            struct AHIRequest *r=sent[voice];
            int side=panning ? (r->ahir_Position==0x10000) : voice;
            check(r->ahir_Type==(bits==8?AHIST_M8S:AHIST_M16S) && r->ahir_Std.io_Length==(unsigned)(8*(bits/8)),"mono plane frame format");
            // On non-panning AHI modes, each logical voice can output one side.
            output[side]+=bits==8 ? ((signed char *)r->ahir_Std.io_Data)[n]*256 : ((short *)r->ahir_Std.io_Data)[n];
        }
        check(output[0]==(stage==1?0:bits==8?1024:1234),"left routing");
        check(output[1]==(stage==0?0:bits==8?-2560:-2345),"right routing");
    }
}
int main(void)
{
    struct Audio a;
    int stage,n,failure,bits;
    for(bits=8;bits<=16;bits+=8) for(stage=0;stage<3;++stage) {
        attempts=sends=0;fail_at=0;
        check(audio_open_bits(&a,22050,8,bits),"open");
        for(n=0;n<8;++n){a.buffer[0][n*2]=stage==1?0:1234;a.buffer[0][n*2+1]=stage==0?0:-2345;}
        check(audio_send(&a,0,8),"first send");check(sends==2,"two stereo voices required");
        check_render(0,stage,bits);check_render(1,stage,bits);
        check(audio_send(&a,1,8),"second send");
        check(a.late_submissions==1,"completed preceding buffer is reported late");
        check(sent[2]->ahir_Link==sent[0] && sent[3]->ahir_Link==sent[1],"independent L/R buffer chains");
        check(!audio_send(&a,0,8),"no reuse of active buffer");
        check(audio_wait(&a,0)==1 && !a.active[0][0] && !a.active[0][1],"wait both voices");
        audio_close(&a);check(!allocations && !opened,"close releases both chains");
    }
    for(failure=1;failure<=11;++failure) {
        attempts=0;fail_at=failure;sends=0;
        check(!audio_open(&a,22050,8),"injected allocation failure");
        check(!allocations && !opened,"partial-open cleanup");
    }
    stereo_mode=1;attempts=sends=fail_at=0;
    check(audio_open(&a,22050,8) && a.interleaved,"stereo-capable mode");
    for(n=0;n<8;++n){a.buffer[0][n*2]=1234;a.buffer[0][n*2+1]=-2345;}
    check(audio_send(&a,0,8) && sends==1,"one request for stereo");
    check(sent[0]->ahir_Type==AHIST_S16S && sent[0]->ahir_Std.io_Length==32,
        "stereo frame format and byte length");
    check(sent[0]->ahir_Position==0x8000 && sent[0]->ahir_Std.io_Data==a.buffer[0],
        "centered interleaved stereo uses original buffer");
    check(((short*)sent[0]->ahir_Std.io_Data)[0]==1234 &&
          ((short*)sent[0]->ahir_Std.io_Data)[1]==-2345,"interleaved LR preserved");
    check(audio_send(&a,1,8) && sends==2 && sent[1]->ahir_Link==sent[0],"one stereo chain");
    check(!audio_send(&a,0,8),"stereo active buffer reuse rejected");
    check(audio_wait(&a,0)==1 && !a.active[0][0],"wait stereo completion");
    audio_close(&a);check(!allocations && !opened,"stereo cleanup");
    for(stereo_mode=0;stereo_mode<=1;++stereo_mode) {
        attempts=sends=fail_at=aborts=0;deferred=1;
        check(audio_open(&a,22050,8),"pending-close open");
        check(audio_send(&a,0,8) && audio_send(&a,1,8),"pending-close send");
        audio_close(&a);check(!allocations && !opened,"pending-close cleanup");
        deferred=0;
    }
    audio_set_volume(NULL,50);
    for(stereo_mode=0;stereo_mode<=1;stereo_mode++) {
        unsigned old_volume;
        attempts=sends=fail_at=aborts=0;deferred=0;
        check(audio_open(&a,22050,8),"volume test open");
        check(a.volume==65536,"default 100 percent");
        a.buffer[0][0]=1234;a.buffer[0][1]=-2345;
        check(audio_send(&a,0,8),"initial full volume send");
        old_volume=sent[0]->ahir_Volume;
        audio_set_volume(&a,25);check(a.volume==16384,"25 percent fixedpoint");
        check(sent[0]->ahir_Volume==old_volume,"queued request remains device owned");
        check(a.buffer[0][0]==1234&&a.buffer[0][1]==-2345,"volume leaves source PCM untouched");
        check(audio_send(&a,1,8),"quarter volume send");
        check(sent[stereo_mode?1:2]->ahir_Volume==16384,"next buffer receives new volume");
        if(!stereo_mode)check(sent[3]->ahir_Volume==16384,"equal gain both sides");
        check(audio_wait(&a,0)==1&&audio_wait(&a,1)==1,"volume test wait");
        sends=0;audio_set_volume(&a,0);check(audio_send(&a,0,8),"mute send");
        check(sent[0]->ahir_Volume==0,"zero percent mute");
        if(!stereo_mode)check(sent[1]->ahir_Volume==0,"mute both channels");
        audio_set_volume(&a,999);check(a.volume==65536,"maximum clamp");
        audio_close(&a);check(!allocations&&!opened,"volume test cleanup");
    }
    puts("PASS AHI: dual mono and interleaved stereo; LR, links, bounds, reuse, failure cleanup, abort-all before wait.");
    return 0;
}
