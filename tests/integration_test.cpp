/* Integration routing, audio identity and meter read-only checks. MIT. */
#include "song_engine.h"
extern "C" {
#include "fmopl.h"
}
#include <vector>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static void check(bool ok,const char* s){if(!ok){fprintf(stderr,"FAIL integration: %s\n",s);exit(1);}}
static void reg(FM_OPL* c,int r,int v){OPLWrite(c,0,r);OPLWrite(c,1,v);}
static void setup(FM_OPL* c){const int slots[]={0,1,2,8,9,10,16,17,18};for(int n=0;n<9;++n){int s=slots[n];for(int k=0;k<2;++k){int o=s+k*3;reg(c,0x20+o,0x21);reg(c,0x40+o,0);reg(c,0x60+o,0xf0);reg(c,0x80+o,0x0f);}reg(c,0xa0+n,0x98);}}
static void activity_test(){
    short b[512];unsigned m,d;int r;
    for(int ch=0;ch<9;++ch){FM_OPL* c=OPLCreate(OPL_TYPE_YM3812,3579545,22050);OPLResetChip(c);setup(c);reg(c,0xb0+ch,0x31);YM3812UpdateOne(c,b,512);
        MD_OPLActivity(c,&m,&d,&r);check(!r && !d && m==(1U<<ch),"nine melodic mappings");OPLDestroy(c);}
    const int bits[]={16,8,4,2,1};
    for(int drum=0;drum<5;++drum){FM_OPL* c=OPLCreate(OPL_TYPE_YM3812,3579545,22050);OPLResetChip(c);setup(c);reg(c,0xbd,0x20|bits[drum]);YM3812UpdateOne(c,b,512);
        MD_OPLActivity(c,&m,&d,&r);check(r && !m && d==(1U<<drum),"five rhythm mappings");reg(c,0xbd,0);MD_OPLActivity(c,&m,&d,&r);check(!r,"rhythm mode transition");OPLDestroy(c);}
}
static void compare(const char* path,unsigned rate,bool fast,bool isopl){
    const unsigned frames=4096,total=frames*30;std::vector<short> expected(total*2),actual(total*2);
    if(isopl){const char* err=0;OplEngine* o=opl_engine_open(path,rate,"fmopl",0,&err);check(o && !err,"direct OPL open");unsigned done=0;while(done<total){unsigned n=opl_engine_render(o,&expected[done*2],total-done);check(!opl_engine_error(o),"direct OPL render");done+=n;if(done<total)check(opl_engine_restart(o),"direct restart");}opl_engine_close(o);}
    else {Vgm_Emu e;e.performance_mode(fast,0);e.ignore_silence(true);check(!e.set_sample_rate(rate)&&!load_vgm(e,path,false)&&!e.start_track(0),"direct MD open");check(!e.play(total*2,&expected[0])&&!e.warning(),"direct MD render");}
    SongEngine e;check(!e.open(path,rate,fast),"facade open");check(e.is_opl()==isopl,"engine routing");
    for(unsigned n=0;n<total;n+=frames){check(!e.play(frames,&actual[n*2]),"facade render");unsigned a,b;bool dac;int mode;e.activity(a,b,dac,mode);check(isopl?mode==1:mode==0,"meter mode");}
    check(expected==actual,"identical PCM with snapshots and repeated EOF");
}
int main(){activity_test();unsigned rates[]={22050,44100};for(unsigned r=0;r<2;++r){compare("tests/stereo.vgm",rates[r],false,false);compare("tests/stereo.vgm",rates[r],true,false);const char* files[]={"tests/tone.rad","tests/tone.hsc","tests/tone.vgm","tests/tone.vgz"};for(int i=0;i<4;++i)compare(files[i],rates[r],false,true);}
    SongEngine e;for(int i=0;i<8;++i){check(!e.open(i%2?"tests/stereo.vgm":"tests/tone.hsc",22050,false),"mixed playlist reopen");short out[8192];check(!e.play(4096,out),"mixed playlist render");}check(e.open("tests/tone.imf",22050,false)!=0,"excluded format");
    puts("PASS integration: routing, both rates/MD qualities, repeated OPL EOF, mixed reopen, nine voices/five drums, snapshot PCM identity");
}

