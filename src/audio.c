/* Original AHI transport for MDGME060. SPDX-License-Identifier: MIT */
#include "audio.h"
#include <string.h>
#ifndef MD_AUDIO_HOST_TEST
#include "keyboard.h"
#include <exec/memory.h>
#include <dos/dos.h>
#include <proto/exec.h>
#include <proto/ahi.h>
#include <utility/hooks.h>
#include <stdio.h>
#include "audio_queue.h"
struct Library *AHIBase;

static ULONG be32(const unsigned char *p)
{ return ((ULONG)p[0]<<24)|((ULONG)p[1]<<16)|((ULONG)p[2]<<8)|p[3]; }

/* Read the selected UNIT 0 mode, not AHI_DEFAULT_ID (the Music Unit).
 * Parsing is bounded to the IFF FORM size and only happens on opening. */
static int unit0_mode(ULONG *mode,ULONG *frequency)
{
    unsigned char h[12], chunk[8], unit[12];
    ULONG left,n;
    FILE *f=fopen("ENV:Sys/ahi.prefs","rb");
    if(!f) f=fopen("ENVARC:Sys/ahi.prefs","rb");
    if(!f) return 0;
    if(fread(h,1,12,f)!=12 || memcmp(h,"FORM",4) || memcmp(h+8,"PREF",4) ||
       be32(h+4)<4 || be32(h+4)>65536) {fclose(f);return 0;}
    left=be32(h+4)-4;
    while(left>=8 && fread(chunk,1,8,f)==8) {
        left-=8;n=be32(chunk+4);
        if(n>left || (n&1)>left-n) break;
        if(!memcmp(chunk,"AHIU",4) && n>=12) {
            if(fread(unit,1,12,f)!=12) break;
            if(unit[0]==0) {*mode=be32(unit+4);*frequency=be32(unit+8);fclose(f);return 1;}
            if(fseek(f,(long)(n-12+(n&1)),SEEK_CUR)) break;
        } else if(fseek(f,(long)(n+(n&1)),SEEK_CUR)) break;
        left-=n+(n&1);
    }
    fclose(f);return 0;
}

static ULONG selected_mode,selected_frequency;
static int audio_mode_stereo(void)
{
    ULONG stereo=0,panning=0;
    if(!unit0_mode(&selected_mode,&selected_frequency)) return 0;
    if(!AHI_GetAudioAttrs(selected_mode,NULL,AHIDB_Stereo,(ULONG)&stereo,
                         AHIDB_Panning,(ULONG)&panning,TAG_DONE)) return 0;
    return stereo && panning;
}

struct DirectAudio {
    struct AHIAudioCtrl *ctrl;
    struct Hook hook;
    struct Task *owner;
    struct AudioQueue queue;
    LONG signal;
    ULONG mask,length[2];
    int clock;
};

/* AHI hook ABI: A0=Hook, A2=AudioCtrl, A1=message. Bridge to normal C ABI.
 * No emulation, allocation, DOS or GUI work is done in this callback. */
extern ULONG md_ahi_sound_entry(void);
__asm__(".text\n.even\n.globl _md_ahi_sound_entry\n_md_ahi_sound_entry:\n"
        "move.l a1,-(sp)\nmove.l a2,-(sp)\nmove.l a0,-(sp)\n"
        "jsr _md_ahi_sound_callback\nlea 12(sp),sp\nrts\n");
ULONG md_ahi_sound_callback(struct Hook *hook,struct AHIAudioCtrl *ctrl,
                            struct AHISoundMessage *message)
{
    struct DirectAudio *d=(struct DirectAudio *)hook->h_Data;
    int next;
    (void)message;
    next=queue_boundary(&d->queue);
    if(d->queue.current>=0)
        AHI_SetSound(0,next>=0 ? (ULONG)next : AHI_NOSOUND,0,
                     next>=0 ? d->length[next] : 0,ctrl,0);
    Signal(d->owner,d->mask);
    return 0;
}
static int direct_open(struct Audio *a,ULONG mode,ULONG frequency)
{
    int i;
    struct DirectAudio *d=AllocMem(sizeof(*d),MEMF_PUBLIC|MEMF_CLEAR);
    if(!d) return 0;
    a->direct=d;d->signal=-1;queue_init(&d->queue);
    d->owner=FindTask(NULL);d->signal=AllocSignal(-1);
    if(d->signal<0) return 0;
    d->mask=1UL<<d->signal;
    d->hook.h_Entry=(HOOKFUNC)md_ahi_sound_entry;d->hook.h_Data=d;
    d->ctrl=AHI_AllocAudio(AHIA_AudioID,mode,AHIA_MixFreq,frequency,
                         AHIA_Channels,1,AHIA_Sounds,2,
                         AHIA_SoundFunc,(ULONG)&d->hook,TAG_DONE);
    if(!d->ctrl) return 0;
    for(i=0;i<2;++i) {
        struct AHISampleInfo sample;
        sample.ahisi_Type=AHIST_S16S;sample.ahisi_Address=a->buffer[i];
        sample.ahisi_Length=a->bytes/4;
        if(AHI_LoadSound(i,AHIST_DYNAMICSAMPLE,&sample,d->ctrl)) return 0;
    }
    return 1;
}
static int direct_send(struct Audio *a,int slot,ULONG frames)
{
    int action;
    struct DirectAudio *d=a->direct;
    if(!d->clock) {
        if(AHI_ControlAudio(d->ctrl,AHIC_Play,TRUE,TAG_DONE)) return 0;
        d->clock=1;
    }
    Disable();
    d->length[slot]=frames;
    action=queue_submit(&d->queue,slot);
    if(action==1) {
        AHI_SetFreq(0,a->rate,d->ctrl,AHISF_IMM);
        AHI_SetVol(0,a->volume,0x8000,d->ctrl,AHISF_IMM);
        AHI_SetSound(0,slot,0,frames,d->ctrl,AHISF_IMM);
    } else if(action==2) {
        AHI_Play(d->ctrl,AHIP_BeginChannel,0,AHIP_LoopFreq,a->rate,
                 AHIP_LoopSound,slot,AHIP_LoopOffset,0,
                 AHIP_LoopLength,frames,AHIP_EndChannel,0,TAG_DONE);
    }
    Enable();
    if(action<0) return 0;
    a->active[slot][0]=1;return 1;
}
static int direct_wait(struct Audio *a,int slot)
{
    struct DirectAudio *d=a->direct;
    while(d->queue.busy[slot]) {
        if(keyboard_stop()) return 0;
        if(Wait(d->mask|keyboard_signal()|SIGBREAKF_CTRL_C)&SIGBREAKF_CTRL_C) return 0;
    }
    a->active[slot][0]=0;return 1;
}
static void direct_close(struct Audio *a)
{
    struct DirectAudio *d=a->direct;
    if(!d) return;
    if(d->ctrl) {
        if(d->clock) AHI_ControlAudio(d->ctrl,AHIC_Play,FALSE,TAG_DONE);
        AHI_FreeAudio(d->ctrl);
    }
    if(d->signal>=0) {SetSignal(0,d->mask);FreeSignal(d->signal);}
    FreeMem(d,sizeof(*d));a->direct=NULL;
    a->active[0][0]=a->active[1][0]=0;
}
#include "audio_direct_planar.h"
#include "audio_direct_volume.h"

#endif

int audio_open(struct Audio *a, ULONG rate, ULONG frames)
{
    return audio_open_bits(a, rate, frames, 16);
}

int audio_open_bits(struct Audio *a, ULONG rate, ULONG frames, int bits)
{
    int i, side;
    memset(a, 0, sizeof(*a));
    if (bits != 8 && bits != 16) return 0;
    a->volume = 0x10000;
    a->bits = bits;
    a->rate = rate;
    a->bytes = frames * 4;
    a->plane_bytes = frames * (bits / 8);
    a->port = CreateMsgPort();
    if (!a->port) goto fail;
    for (i = 0; i < 2; ++i) {
        a->buffer[i] = (short *)AllocMem(a->bytes, MEMF_PUBLIC | MEMF_CLEAR);
        if (!a->buffer[i]) goto fail;
        for (side = 0; side < 2; ++side) {
            a->plane[i][side] = (unsigned char *)AllocMem(a->plane_bytes, MEMF_PUBLIC | MEMF_CLEAR);
            if (!a->plane[i][side]) goto fail;
            a->req[i][side] = (struct AHIRequest *)CreateIORequest(a->port, sizeof(struct AHIRequest));
            if (!a->req[i][side]) goto fail;
        }
    }
    a->req[0][0]->ahir_Version = 4;
#ifdef MD_AUDIO_HOST_TEST
    if (OpenDevice(AHINAME, AHI_DEFAULT_UNIT, (struct IORequest *)a->req[0][0], 0)) goto fail;
#else
    if (OpenDevice(AHINAME, AHI_NO_UNIT, (struct IORequest *)a->req[0][0], 0)) goto fail;
#endif
    a->opened = 1;
#ifndef MD_AUDIO_HOST_TEST
    AHIBase=(struct Library *)a->req[0][0]->ahir_Std.io_Device;
#endif
    a->interleaved=bits==16 && audio_mode_stereo();
#ifndef MD_AUDIO_HOST_TEST
    if(a->interleaved) {
        if(!direct_open(a,selected_mode,selected_frequency)) goto fail;
        return 1;
    }
    if(bits==16) {
        ULONG mode,frequency,maxchannels=0;
        if(unit0_mode(&mode,&frequency) && frequency &&
           AHI_GetAudioAttrs(mode,NULL,AHIDB_MaxChannels,(ULONG)&maxchannels,TAG_DONE) && maxchannels>=2) {
            if(!planar_direct_open(a,mode,frequency))goto fail;
            return 1;
        }
    }
    CloseDevice((struct IORequest *)a->req[0][0]);a->opened=0;
    a->req[0][0]->ahir_Version=4;
    if(OpenDevice(AHINAME,AHI_DEFAULT_UNIT,(struct IORequest *)a->req[0][0],0)) goto fail;
    a->opened=1;AHIBase=(struct Library *)a->req[0][0]->ahir_Std.io_Device;
#endif
    for (i = 0; i < 2; ++i) for (side = 0; side < 2; ++side)
        if (i || side) CopyMem(a->req[0][0], a->req[i][side], sizeof(struct AHIRequest));
    return 1;
fail:
    audio_close(a);
    return 0;
}

int audio_wait(struct Audio *a, int slot)
{
#ifndef MD_AUDIO_HOST_TEST
    if(a->direct) return a->direct_planar?planar_direct_wait(a,slot):direct_wait(a,slot);
#endif
    int side;
    ULONG mask = 1UL << a->port->mp_SigBit;
    for (side = 0; side < 2; ++side) {
        struct IORequest *r = (struct IORequest *)a->req[slot][side];
        if (!a->active[slot][side]) continue;
        while (!CheckIO(r)) {
            if (keyboard_stop()) return 0;
            if (Wait(mask | keyboard_signal() | SIGBREAKF_CTRL_C) & SIGBREAKF_CTRL_C) return 0;
        }
        WaitIO(r);
        a->active[slot][side] = 0;
        if (r->io_Error) return -1;
    }
    return 1;
}

int audio_send(struct Audio *a, int slot, ULONG frames)
{
    int side;
    ULONG i;
    if (a->active[slot][0] || a->active[slot][1] || frames > a->bytes / 4) return 0;
#ifndef MD_AUDIO_HOST_TEST
    if(a->direct) return a->direct_planar?planar_direct_send(a,slot,frames):direct_send(a,slot,frames);
#endif
    if(a->interleaved) {
        struct AHIRequest *r=a->req[slot][0];
        if(a->active[slot^1][0] && CheckIO((struct IORequest *)a->req[slot^1][0]))
            ++a->late_submissions;
        r->ahir_Std.io_Command=CMD_WRITE;
        r->ahir_Std.io_Data=a->buffer[slot];
        r->ahir_Std.io_Length=frames*4;
        r->ahir_Std.io_Offset=0;r->ahir_Std.io_Flags=0;
        r->ahir_Frequency=a->rate;r->ahir_Type=AHIST_S16S;
        r->ahir_Volume=a->volume;r->ahir_Position=0x8000;
        r->ahir_Link=a->active[slot^1][0] ? a->req[slot^1][0] : NULL;
        SendIO((struct IORequest *)r);a->active[slot][0]=1;
        return 1;
    }
    /* Send mono planes: do not make AHI read/mix the full stereo source twice. */
    if (a->bits == 8) {
        for (i = 0; i < frames; ++i) {
            a->plane[slot][0][i] = (unsigned short)a->buffer[slot][i*2] >> 8;
            a->plane[slot][1][i] = (unsigned short)a->buffer[slot][i*2+1] >> 8;
        }
    } else {
        short *left = (short *)a->plane[slot][0];
        short *right = (short *)a->plane[slot][1];
        for (i = 0; i < frames; ++i) {
            left[i] = a->buffer[slot][i*2];
            right[i] = a->buffer[slot][i*2+1];
        }
    }
    if ((a->active[slot^1][0] && CheckIO((struct IORequest *)a->req[slot^1][0])) ||
        (a->active[slot^1][1] && CheckIO((struct IORequest *)a->req[slot^1][1])))
        ++a->late_submissions;
    for (side = 0; side < 2; ++side) {
        struct AHIRequest *r = a->req[slot][side];
        r->ahir_Std.io_Command = CMD_WRITE;
        r->ahir_Std.io_Data = a->plane[slot][side];
        r->ahir_Std.io_Length = frames * (a->bits / 8);
        r->ahir_Std.io_Offset = 0;
        r->ahir_Std.io_Flags = 0;
        r->ahir_Frequency = a->rate;
        r->ahir_Type = a->bits == 8 ? AHIST_M8S : AHIST_M16S;
        r->ahir_Volume = a->volume;
        r->ahir_Position = side ? 0x10000 : 0;
        r->ahir_Link = a->active[slot ^ 1][side] ? a->req[slot ^ 1][side] : NULL;
        SendIO((struct IORequest *)r);
        a->active[slot][side] = 1;
    }
    return 1;
}

void audio_close(struct Audio *a)
{
    int i, side;
#ifndef MD_AUDIO_HOST_TEST
    if(a->direct_planar)planar_direct_close(a);else direct_close(a);
#endif
    for (i = 0; i < 2; ++i) for (side = 0; side < 2; ++side) if (a->active[i][side]) {
        struct IORequest *r = (struct IORequest *)a->req[i][side];
        if (!CheckIO(r)) AbortIO(r);
    }
    /* Abort every queued request before waiting on either linked chain. */
    for (i = 0; i < 2; ++i) for (side = 0; side < 2; ++side) if (a->active[i][side]) {
        struct IORequest *r = (struct IORequest *)a->req[i][side];
        WaitIO(r);
        a->active[i][side] = 0;
    }
    if (a->opened) CloseDevice((struct IORequest *)a->req[0][0]);
#ifndef MD_AUDIO_HOST_TEST
    AHIBase=NULL;
#endif
    for (i = 0; i < 2; ++i) {
        for (side = 0; side < 2; ++side)
            if (a->req[i][side]) DeleteIORequest((struct IORequest *)a->req[i][side]);
        for (side = 0; side < 2; ++side)
            if (a->plane[i][side]) FreeMem(a->plane[i][side], a->plane_bytes);
        if (a->buffer[i]) FreeMem(a->buffer[i], a->bytes);
    }
    if (a->port) DeleteMsgPort(a->port);
    memset(a, 0, sizeof(*a));
}


void audio_set_volume(struct Audio *a, unsigned percent)
{
    ULONG level;
    if(!a)return;
    if(percent>100)percent=100;
    level=((ULONG)percent*65536+50)/100;
#ifndef MD_AUDIO_HOST_TEST
    Disable();
#endif
    a->volume=level;
#ifndef MD_AUDIO_HOST_TEST
    if(a->direct)audio_direct_volume(a);
    Enable();
#endif
}