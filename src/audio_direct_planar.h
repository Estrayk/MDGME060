/* Low-level AHI backend for fixed-side stereo modes. MIT.
 * Included after the native AHI/Exec declarations in audio.c. */
struct PlanarDirectAudio {
    struct AHIAudioCtrl *ctrl;
    struct Hook hook;
    struct Task *owner;
    struct AudioQueue queue[2];
    LONG signal;
    ULONG mask,length[2];
    int clock;
};
extern ULONG md_ahi_planar_sound_entry(void);
#ifndef MD_DIRECT_HOST_TEST
__asm__(".text\n.even\n.globl _md_ahi_planar_sound_entry\n_md_ahi_planar_sound_entry:\n"
        "move.l a1,-(sp)\nmove.l a2,-(sp)\nmove.l a0,-(sp)\n"
        "jsr _md_ahi_planar_sound_callback\nlea 12(sp),sp\nrts\n");
#endif
ULONG md_ahi_planar_sound_callback(struct Hook *hook,struct AHIAudioCtrl *ctrl,
                            struct AHISoundMessage *message)
{
    struct PlanarDirectAudio *d=(struct PlanarDirectAudio*)hook->h_Data;
    unsigned side=message->ahism_Channel;
    int next;
    if(side>=2)return 0;
    next=queue_boundary(&d->queue[side]);
    if(d->queue[side].current>=0)
        AHI_SetSound(side,next>=0?(ULONG)(next*2+side):AHI_NOSOUND,0,
                     next>=0?d->length[next]:0,ctrl,0);
    Signal(d->owner,d->mask);
    return 0;
}
static int planar_direct_open(struct Audio*a,ULONG mode,ULONG frequency)
{
    int i,side;
    struct PlanarDirectAudio*d=AllocMem(sizeof(*d),MEMF_PUBLIC|MEMF_CLEAR);
    if(!d)return 0;
    a->direct=d;a->direct_planar=1;d->signal=-1;
    queue_init(&d->queue[0]);queue_init(&d->queue[1]);
    d->owner=FindTask(NULL);d->signal=AllocSignal(-1);
    if(d->signal<0)return 0;
    d->mask=1UL<<d->signal;
    d->hook.h_Entry=(HOOKFUNC)md_ahi_planar_sound_entry;d->hook.h_Data=d;
    d->ctrl=AHI_AllocAudio(AHIA_AudioID,mode,AHIA_MixFreq,frequency,
                         AHIA_Channels,2,AHIA_Sounds,4,
                         AHIA_SoundFunc,(ULONG)&d->hook,TAG_DONE);
    if(!d->ctrl)return 0;
    for(i=0;i<2;i++)for(side=0;side<2;side++){
        struct AHISampleInfo sample;
        sample.ahisi_Type=AHIST_M16S;sample.ahisi_Address=a->plane[i][side];
        sample.ahisi_Length=a->bytes/4;
        if(AHI_LoadSound(i*2+side,AHIST_DYNAMICSAMPLE,&sample,d->ctrl))return 0;
    }
    return 1;
}
static int planar_direct_send(struct Audio*a,int slot,ULONG frames)
{
    int action[2],side;ULONG i;
    struct PlanarDirectAudio*d=a->direct;
    short*l,*r;
    if(slot<0||slot>1||frames>a->bytes/4||d->queue[0].busy[slot]||d->queue[1].busy[slot])return 0;
    l=(short*)a->plane[slot][0];r=(short*)a->plane[slot][1];
    for(i=0;i<frames;i++){l[i]=a->buffer[slot][i*2];r[i]=a->buffer[slot][i*2+1];}
    if(!d->clock){if(AHI_ControlAudio(d->ctrl,AHIC_Play,TRUE,TAG_DONE))return 0;d->clock=1;}
    Disable();
    d->length[slot]=frames;
    for(side=0;side<2;side++)action[side]=queue_submit(&d->queue[side],slot);
    for(side=0;side<2;side++){
        if(action[side]==1){
            AHI_SetFreq(side,a->rate,d->ctrl,AHISF_IMM);
            AHI_SetVol(side,a->volume,side?0x10000:0,d->ctrl,AHISF_IMM);
            AHI_SetSound(side,slot*2+side,0,frames,d->ctrl,AHISF_IMM);
        }else if(action[side]==2){
            AHI_Play(d->ctrl,AHIP_BeginChannel,side,AHIP_LoopFreq,a->rate,
                     AHIP_LoopSound,slot*2+side,AHIP_LoopOffset,0,
                     AHIP_LoopLength,frames,AHIP_EndChannel,0,TAG_DONE);
        }
    }
    Enable();
    if(action[0]<0||action[1]<0)return 0;
    a->active[slot][0]=1;return 1;
}
static int planar_direct_wait(struct Audio*a,int slot)
{
    struct PlanarDirectAudio*d=a->direct;
    while(d->queue[0].busy[slot]||d->queue[1].busy[slot]){
        if(keyboard_stop())return 0;
        if(Wait(d->mask|keyboard_signal()|SIGBREAKF_CTRL_C)&SIGBREAKF_CTRL_C)return 0;
    }
    a->active[slot][0]=0;return 1;
}
static void planar_direct_close(struct Audio*a)
{
    struct PlanarDirectAudio*d=a->direct;if(!d)return;
    if(d->ctrl){if(d->clock)AHI_ControlAudio(d->ctrl,AHIC_Play,FALSE,TAG_DONE);AHI_FreeAudio(d->ctrl);}
    if(d->signal>=0){SetSignal(0,d->mask);FreeSignal(d->signal);}
    FreeMem(d,sizeof(*d));a->direct=NULL;
    a->active[0][0]=a->active[1][0]=0;
}
