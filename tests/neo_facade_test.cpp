#include "song_engine.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <vector>
static void ck(bool b,const char*s){if(!b){fprintf(stderr,"FAIL Neo GUI integration: %s\n",s);exit(1);}}
int main(int argc,char**argv){const char*file=argc>1?argv[1]:"tests/neo-fm.vgm";
for(unsigned rate=22050;rate<=44100;rate*=2){const char*err=0;NeoEngine*direct=neo_engine_open(file,rate,"mame",0,&err);ck(direct&&!err,"direct open");neo_engine_loop(direct,1);SongEngine song;ck(!song.open(file,rate,false)&&song.is_neo()&&!song.is_x68()&&!song.is_opl(),"Neo routing");std::vector<short>a(8192),b(8192);for(unsigned block=0;block<80;block++){ck(neo_engine_render(direct,a.data(),4096)==4096,"direct render");ck(!song.play(4096,b.data()),"facade render");unsigned x,y;bool dac;int mode;for(unsigned k=0;k<20;k++){song.activity(x,y,dac,mode);ck(mode==4&&x<128&&y<128&&!dac,"7 plus7 snapshot");}ck(a==b,"PCM unaffected by snapshots/facade");}neo_engine_close(direct);}
const char*fixtures[]={"tests/neo-fm.vgm","tests/neo-ssg.vgm","tests/neo-a.vgm","tests/neo-b.vgm"};const unsigned top[]={1,16,0,0},bottom[]={0,0,1,64};SongEngine song;
for(unsigned i=0;i<4;i++){ck(!song.open(fixtures[i],22050,false),"activity fixture open");short out[128];ck(!song.play(64,out),"activity fixture play");unsigned x,y;bool dac;int m;song.activity(x,y,dac,m);ck(x==top[i]&&y==bottom[i],"FM/SSG/A/B lamp bit mapping");}
ck(!song.open("tests/neo-tags.vgm",22050,false),"metadata open");track_info_t info;song.info(info);ck(!strcmp(info.song,"Neo title")&&!strcmp(info.game,"Neo game")&&!strcmp(info.author,"Neo composer"),"GD3 metadata");
const char*playlist[]={"tests/stereo.vgm","tests/tone.hsc","tests/neo-fm.vgm","tests/ym.vgm","tests/tone.rad","tests/neo-b.vgm","tests/tone.vgz"};for(unsigned i=0;i<7;i++){ck(!song.open(playlist[i],22050,true),"mixed playlist open");short out[8192];ck(!song.play(4096,out),"mixed playlist playback");}ck(song.open("tests/missing.vgz",22050,false)!=0,"failed open");ck(!song.open("tests/neo-fm.vgm",22050,false),"recover failed open");puts("PASS Neo GUI facade: exact PCM, metadata, 7+7 indicators, all engine transitions");}
