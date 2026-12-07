/* Original multi-format fixtures and timing comparisons. MIT. */
#include "opl_engine.h"
#include <vector>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zlib.h>
typedef std::vector<unsigned char> Bytes;
static void check(bool ok,const char* s){if(!ok){fprintf(stderr,"FAIL formats: %s\n",s);exit(1);}}
static void w(Bytes& b,unsigned at,unsigned v){b[at]=v;b[at+1]=v>>8;}
static void u32(Bytes& b,unsigned at,unsigned v){for(int i=0;i<4;++i)b[at+i]=v>>(8*i);}
static void save(const char* p,const Bytes& b){FILE* f=fopen(p,"wb");check(f!=0,"save");check(fwrite(&b[0],1,b.size(),f)==b.size(),"write");fclose(f);}
static void fixtures(){
    Bytes hsc(2739,0);unsigned char inst[]={1,1,0,25,0xf2,0xf2,0x34,0x34,0,0,0,0};
    for(int c=0;c<9;++c)memcpy(&hsc[c*12],inst,12);
    memset(&hsc[1536],255,51);hsc[1536]=0;hsc[1587]=49;
    save("tests/tone.hsc",hsc);
    Bytes rad(101,0);memcpy(&rad[0],"RAD by REALiTY!!",16);rad[16]=0x10;rad[17]=3;
    rad[18]=1;unsigned char rins[]={1,1,25,0,0xf2,0xf2,0x34,0x34,0,0,0};memcpy(&rad[19],rins,11);
    rad[31]=1;rad[32]=0;w(rad,33,97);rad[97]=0x80;rad[98]=0x80;rad[99]=0x41;rad[100]=0x10;
    save("tests/tone.rad",rad);rad[16]=0x21;save("tests/opl3.rad",rad);
    Bytes vgm(128,0);memcpy(&vgm[0],"Vgm ",4);u32(vgm,8,0x151);u32(vgm,0x34,128-0x34);u32(vgm,0x50,3579545);
    unsigned char setup[]={0x01,0x20,0x20,1,0x23,1,0x40,25,0x43,0,0x60,0xf2,0x63,0xf2,0x80,0x34,0x83,0x34,0xc0,0,0xa0,0x98,0xb0,0x31};
    for(unsigned n=0;n<sizeof setup;n+=2){vgm.push_back(0x5a);vgm.push_back(setup[n]);vgm.push_back(setup[n+1]);}
    // Include every short wait and zero delay; each must remain in the timebase.
    for(int n=0;n<16;++n)vgm.push_back(0x70+n);
    vgm.push_back(0x61);vgm.push_back(0);vgm.push_back(0);
    vgm.push_back(0x62);vgm.push_back(0x63);
    vgm.push_back(0x61);vgm.push_back(0xff);vgm.push_back(0xff);
    vgm.push_back(0x5a);vgm.push_back(0xb0);vgm.push_back(0x11);
    vgm.push_back(0x61);vgm.push_back(0x44);vgm.push_back(0xac);vgm.push_back(0x66);
    u32(vgm,4,vgm.size()-4);save("tests/tone.vgm",vgm);
    gzFile f=gzopen("tests/tone.vgz","wb");check(f!=0,"gzip open");check(gzwrite(f,&vgm[0],vgm.size())==(int)vgm.size(),"gzip write");check(gzclose(f)==Z_OK,"gzip close");
    Bytes dual=vgm;u32(dual,0x50,3579545|0x40000000U);save("tests/dual.vgm",dual);
    Bytes bad=vgm;bad[128]=0x5e;save("tests/opl3.vgm",bad);
    bad=vgm;bad.pop_back();u32(bad,4,bad.size()-4);save("tests/truncated.vgm",bad);
}
static std::vector<short> render(const char* path,unsigned rate,unsigned block,unsigned* frames=0){
    const char* err=0;OplEngine* e=opl_engine_open(path,rate,"fmopl",0,&err);
    if(err)fprintf(stderr,"%s: %s\n",path,err);check(e!=0,"open");
    short pcm[8192];std::vector<short> out;
    while(out.size()<rate*8){unsigned want=block;if(want>rate*4-out.size()/2)want=rate*4-out.size()/2;unsigned got=opl_engine_render(e,pcm,want);check(!opl_engine_error(e),"render error");if(!got)break;
        out.insert(out.end(),pcm,pcm+got*2);}
    unsigned nonzero=0;for(unsigned i=0;i<out.size();i+=2){check(out[i]==out[i+1],"mono stereo");if(out[i])++nonzero;}
    check(nonzero>100,"non-silent output");
    check(opl_engine_restart(e)!=0,"restart");unsigned got=opl_engine_render(e,pcm,block);
    check(got*2<=out.size() && !memcmp(pcm,&out[0],got*4),"restart PCM");
    if(frames)*frames=out.size()/2;opl_engine_close(e);return out;
}
int main(int argc,char** argv){
    fixtures();const char* files[]={"tests/tone.rad","tests/tone.hsc","tests/tone.vgm","tests/tone.vgz"};
    unsigned rates[]={8000,11025,22050,44100,48000};
    for(unsigned f=0;f<4;++f)for(unsigned r=0;r<5;++r){unsigned frames;
        std::vector<short> a=render(files[f],rates[r],4096,&frames);
        check(a==render(files[f],rates[r],123),"123-frame continuity");
        check(a==render(files[f],rates[r],1),"one-frame continuity");
        if(f>=2){unsigned ticks=136+735+882+65535+44100;check(frames==(unsigned)((unsigned long long)rates[r]*ticks/44100),"VGM exact duration incl short waits");}
        printf("PASS %s %u Hz: continuity, restart, mono and timing\n",files[f],rates[r]);
    }
    check(render("tests/tone.vgm",22050,123)==render("tests/tone.vgz",22050,4096),"gzip PCM equality");
    const char* rejected[]={"tests/dual.vgm","tests/opl3.vgm","tests/truncated.vgm","tests/opl3.rad","tests/tone.imf","tests/tone.cmf","tests/tone.dro","tests/tone.a2m","tests/tone.a2t"};
    for(unsigned n=0;n<sizeof rejected/sizeof *rejected;++n){const char* err=0;OplEngine* e=opl_engine_open(rejected[n],22050,"fmopl",0,&err);check(!e && err,"excluded/bad format rejection");}
    for(int n=1;n<argc;++n){render(argv[n],22050,123);printf("PASS supplied file %s\n",argv[n]);}
    puts("PASS selected formats and rejection scope");
}

