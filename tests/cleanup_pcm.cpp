/* Differential fixture stream for the production build cleanup. MIT. */
#include "song_engine.h"
#include <stdio.h>
#include <stdlib.h>
int main(int argc,char**argv){
    if(argc!=2)return 2;FILE*f=fopen(argv[1],"wb");if(!f)return 2;
    const char* files[]={"tests/stereo.vgm","tests/dac.vgz","tests/stream-native.vgm","tests/tone.vgz","tests/tone.d00","tests/tone.rad","tests/tone.hsc","tests/ym.vgm","tests/pcm.vgm","tests/loop.vgm","tests/neo-fm.vgm","tests/neo-ssg.vgm","tests/neo-a.vgm","tests/neo-b.vgm"};
    SongEngine song;short pcm[8192];unsigned count=0;
    for(unsigned i=0;i<sizeof(files)/sizeof(*files);i++)for(unsigned r=22050;r<=44100;r*=2)for(unsigned fast=0;fast<2;fast++){
        const char*err=song.open(files[i],r,fast!=0);if(err){fprintf(stderr,"%s: %s\n",files[i],err);return 1;}
        for(unsigned j=0;j<12;j++){
            unsigned n=(j&1)?4096:256;
            err=song.play(n,pcm);if(err){fprintf(stderr,"%s: %s\n",files[i],err);return 1;}
            if(fwrite(pcm,4,n,f)!=n)return 2;
            unsigned a,b;bool dac;int mode;song.activity(a,b,dac,mode);
            unsigned state[]={a,b,(unsigned)dac,(unsigned)mode};if(fwrite(state,sizeof state,1,f)!=1)return 2;
            count+=n;
        }
    }
    if(fclose(f))return 2;printf("PASS cleanup fixture stream: %u stereo frames, all engines, both rates/modes\n",count);return 0;
}
