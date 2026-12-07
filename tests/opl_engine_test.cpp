/* Original synthetic EdLib fixture, MIT; no third-party music distributed. */
#include "opl_engine.h"
#include <vector>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static void check(bool b,const char* s){if(!b){fprintf(stderr,"FAIL: %s\n",s);exit(1);}}
static void word(std::vector<unsigned char>& b,unsigned pos,unsigned val){b[pos]=val;b[pos+1]=val>>8;}
static void fixture(const char* path,unsigned hz,bool loop){
    std::vector<unsigned char> b(240,0);
    memcpy(&b[0],"JCH\x26\x02\x66",6);b[7]=3;b[8]=hz;b[9]=2;
    memcpy(&b[11],"OPLTest original tone",21);memcpy(&b[43],"Estrayk test fixture",21);
    word(b,107,120);word(b,109,200);word(b,111,184);word(b,113,238);
    word(b,120,204);word(b,152,204); // two subsongs; channel 1 only
    // carrier and modulator: fast attack, slow release, ordinary sine FM
    unsigned char instrument[16]={0xf2,0x34,0,1,0,0xf2,0x34,25,1,0,0,0,0,0,0,0};
    memcpy(&b[184],instrument,16);
    word(b,200,212);word(b,204,255);word(b,206,0);
    word(b,208,loop?0xffff:0xfffe);word(b,210,0);
    word(b,212,0xc000);word(b,214,0x0c30);word(b,216,0x0c34);
    word(b,218,0x0c37);word(b,220,0x0c00);word(b,222,0xffff);
    FILE* f=fopen(path,"wb");check(f!=0,"fixture open");check(fwrite(&b[0],1,b.size(),f)==b.size(),"fixture write");fclose(f);
}
static std::vector<short> render(const char* path,unsigned rate,const char* core,unsigned block,unsigned song=0,unsigned seconds=12){
    const char* error=0;OplEngine* e=opl_engine_open(path,rate,core,song,&error);
    if(error)fprintf(stderr,"%s: %s\n",path,error);check(e!=0,"engine open");
    check(opl_engine_subsongs(e)>=1,"subsongs");
    std::vector<short> out;short pcm[8192];
    unsigned total=0;
    while(total<rate*seconds){unsigned want=block;if(want>rate*seconds-total)want=rate*seconds-total;
        unsigned got=opl_engine_render(e,pcm,want);check(!opl_engine_error(e),"valid command stream");if(!got)break;
        out.insert(out.end(),pcm,pcm+got*2);total+=got;
    }
    check(total>0,"generated frames");
    unsigned nonzero=0;for(unsigned n=0;n<out.size();++n)if(out[n])++nonzero;
    for(unsigned n=0;n<out.size();n+=2)check(out[n]==out[n+1],"OPL2 mono on both outputs");
    check(nonzero>100,"audible output");
    check(opl_engine_restart(e)!=0,"restart");
    unsigned got=opl_engine_render(e,pcm,block);
    check(got*2<=out.size() && !memcmp(pcm,&out[0],got*4),"restart matches start");
    opl_engine_close(e);return out;
}
int main(int argc,char** argv){
    fixture("tests/tone.d00",70,false);fixture("tests/loop.d00",73,true);
    FILE* source=fopen("tests/tone.d00","rb");check(source!=0,"old fixture source");
    std::vector<unsigned char> old(240);check(fread(&old[0],1,240,source)==240,"fixture read");fclose(source);
    memset(&old[0],0,120);old[0]=1;old[1]=70;old[2]=2;
    word(old,3,120);word(old,5,200);word(old,7,184);word(old,9,238);word(old,11,238);
    FILE* oldfile=fopen("tests/old.d00","wb");check(oldfile!=0,"old fixture");fwrite(&old[0],1,old.size(),oldfile);fclose(oldfile);
    std::vector<unsigned char> reheader(107,0);memcpy(&reheader[0],"JCH\x26\x02\x66",6);reheader[7]=0x81;
    reheader.insert(reheader.end(),old.begin(),old.end());
    FILE* rh=fopen("tests/reheader.d00","wb");check(rh!=0,"reheader fixture");fwrite(&reheader[0],1,reheader.size(),rh);fclose(rh);
    const char* cores[]={"fmopl"};const unsigned rates[]={8000,11025,22050,44100,48000};
    for(int c=0;c<1;++c)for(int r=0;r<5;++r)for(int f=0;f<2;++f){
        const char* path=f?"tests/loop.d00":"tests/tone.d00";
        std::vector<short> a=render(path,rates[r],cores[c],4096);
        check(a==render(path,rates[r],cores[c],123),"buffer continuity (123)");
        check(a==render(path,rates[r],cores[c],1),"buffer continuity (1)");
        check(a==render(path,rates[r],cores[c],517,1),"subsong 2");
        printf("PASS %s %u Hz %s: block sizes, restart and subsongs\n",cores[c],rates[r],path);
    }
    for(int c=0;c<1;++c)check(render("tests/old.d00",22050,cores[c],123)==render("tests/reheader.d00",22050,cores[c],4096),"reheadered legacy song");
    const char* err=0;OplEngine* e=opl_engine_open("tests/tone.d00",22050,"invalid",0,&err);check(!e && err,"invalid core");
    e=opl_engine_open("tests/tone.d00",22050,"fmopl",2,&err);check(!e && err,"invalid subsong");
    FILE* bad=fopen("tests/bad.d00","wb");fputs("JCH",bad);fclose(bad);
    e=opl_engine_open("tests/bad.d00",22050,"fmopl",0,&err);check(!e && err,"short input");
    e=opl_engine_open("tests/missing.d00",22050,"fmopl",0,&err);check(!e && err,"missing input");
    if(argc>1){for(int c=0;c<1;++c){std::vector<short> a=render(argv[1],22050,cores[c],4096,0,60);
        check(a==render(argv[1],22050,cores[c],123,0,60),"user D00 continuity");
        printf("PASS supplied D00 %s: %u stereo frames, consistent buffers and restart\n",cores[c],(unsigned)a.size()/2);
    }}
    FILE* cyc=fopen("tests/tone.d00","r+b");check(cyc!=0,"cycle fixture");
    fseek(cyc,206,SEEK_SET);unsigned char jump[]={255,255,0,0};fwrite(jump,1,4,cyc);fclose(cyc);
    e=opl_engine_open("tests/tone.d00",22050,"fmopl",0,&err);check(e!=0,"cycle load");
    short cyclebuf[4096];opl_engine_render(e,cyclebuf,2048);
    check(opl_engine_error(e)!=0,"command cycle bounded/reported");opl_engine_close(e);
    fixture("tests/tone.d00",70,false);
    puts("PASS validation, legacy reheaders, bounded invalid cycle and lifecycle");
}
