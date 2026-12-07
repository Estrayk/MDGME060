/* Called only by the owner task; audio_set_volume holds the short Exec guard.
 * No allocations, sample processing or queued-request mutations. MIT. */
static void audio_direct_volume(struct Audio *a)
{
    struct AHIAudioCtrl *ctrl;
    if(a->direct_planar){
        ctrl=((struct PlanarDirectAudio*)a->direct)->ctrl;
        if(ctrl){
            AHI_SetVol(0,a->volume,0,ctrl,AHISF_IMM);
            AHI_SetVol(1,a->volume,0x10000,ctrl,AHISF_IMM);
        }
    }else{
        ctrl=((struct DirectAudio*)a->direct)->ctrl;
        if(ctrl)AHI_SetVol(0,a->volume,0x8000,ctrl,AHISF_IMM);
    }
}
