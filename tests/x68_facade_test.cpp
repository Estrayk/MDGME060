/* Multi-engine routing and state lifetime checks. MIT. */
#include "song_engine.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <vector>
static void check(bool b,const char* s){if(!b){fprintf(stderr,"FAIL facade: %s\n",s);exit(1);}}
int main(int argc,char** argv){const char* file=argc>1?argv[1]:"tests/ym.vgm";const unsigned frames=4096,total=frames*80;
    std::vector<short> a(total*2),b(total*2);const char* err=0;
    X68Engine* direct=x68_engine_open(file,22050,"jarek",0,&err);check(direct&&!err,"direct open");x68_engine_loop(direct,1);check(x68_engine_render(direct,&a[0],total)==total,"direct render");x68_engine_close(direct);
    SongEngine song;check(!song.open(file,22050,false)&&song.is_x68()&&!song.is_opl(),"X68000 routing");
    for(unsigned pos=0;pos<total;pos+=frames){check(!song.play(frames,&b[pos*2]),"facade render");unsigned first,second;bool dac;int mode;song.activity(first,second,dac,mode);check(mode==3&&!dac&&first<256&&second<2,"X68000 lamp layout");}
    check(a==b,"facade PCM and snapshots");
    const char* playlist[]={"tests/stereo.vgm","tests/tone.hsc",file,"tests/tone.rad",file,"tests/tone.vgz"};
    for(unsigned i=0;i<sizeof playlist/sizeof *playlist;++i){check(!song.open(playlist[i],22050,true),"mixed playlist open");short pcm[8192];check(!song.play(frames,pcm),"mixed playback");}
    puts("PASS facade: X68000/direct PCM, activity layout, MD/OPL2/X68000 transitions");
}
