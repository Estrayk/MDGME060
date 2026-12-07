/* Local diagnostic: render an arbitrary user file without audio hardware. */
#include "engine.h"
#include <stdio.h>
#include <stdlib.h>
int main(int argc,char **argv)
{
    if(argc<2)return 1;
    int seconds=argc>2?atoi(argv[2]):30;
    Vgm_Emu emu;
    const char *err=emu.set_sample_rate(22050);if(!err)err=load_vgm(emu,argv[1]);if(!err)err=emu.start_track(0);
    if(err){fprintf(stderr,"%s\n",err);return 2;}
    track_info_t info;if(!emu.track_info(&info,0))printf("%s / %s, length %ld ms, loop %ld ms\n",info.game,info.song,info.length,info.loop_length);
    short pcm[2048*2];unsigned long hash=2166136261UL;unsigned long frames=0,nonzero=0;
    while(frames<(unsigned long)seconds*22050){unsigned n=2048;if(n>(unsigned long)seconds*22050-frames)n=seconds*22050-frames;err=emu.play(n*2,pcm);if(err){fprintf(stderr,"%s\n",err);return 3;}const char *w=emu.warning();if(w){fprintf(stderr,"GME: %s\n",w);return 4;}for(unsigned i=0;i<n*2;++i){hash=(hash^(unsigned short)pcm[i])*16777619UL;if(pcm[i])++nonzero;}frames+=n;}
    printf("PASS file: %.2f seconds rendered without warnings, nonzero=%lu, hash=%08lx\n",frames/22050.0,nonzero,hash);return 0;
}
