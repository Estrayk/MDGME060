/* Original fixtures and real-file continuity checks. MIT. */
#include "x68_engine.h"
#include "x68_cores.h"
#include <vector>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zlib.h>
#include <stdint.h>
static void check(bool b,const char* s){if(!b){fprintf(stderr,"FAIL X68: %s\n",s);exit(1);}}
static void put(std::vector<unsigned char>& b,unsigned p,unsigned n){for(int i=0;i<4;++i)b[p+i]=n>>(8*i);}
static void write(const char* path,std::vector<unsigned char> b){put(b,4,b.size()-4);FILE* f=fopen(path,"wb");check(f!=0,"fixture open");check(fwrite(&b[0],1,b.size(),f)==b.size(),"write");fclose(f);}
static void reg(std::vector<unsigned char>& b,int op,int r,int v){b.push_back(op);b.push_back(r);b.push_back(v);}
static void wait(std::vector<unsigned char>& b,unsigned ticks){b.push_back(0x61);b.push_back(ticks);b.push_back(ticks>>8);}
static void fixtures(){std::vector<unsigned char> b(192,0);memcpy(&b[0],"Vgm ",4);put(b,8,0x161);put(b,0x34,192-0x34);put(b,0x30,4000000);put(b,0x90,8000000);b[0x94]=6;
    for(int ch=0;ch<8;++ch){reg(b,0x54,0x20+ch,0x47);reg(b,0x54,0x28+ch,0x4a);for(int op=0;op<4;++op){unsigned r=ch+op*8;reg(b,0x54,0x40+r,1);reg(b,0x54,0x60+r,0x28);reg(b,0x54,0x80+r,0x1f);reg(b,0x54,0xa0+r,0);reg(b,0x54,0xc0+r,0);reg(b,0x54,0xe0+r,0x0f);}}
    // Each voice is independently keyed on and released; all output is left.
    for(int ch=0;ch<8;++ch){reg(b,0x54,8,0x78|ch);wait(b,11025);reg(b,0x54,8,ch);wait(b,11025);}
    b.push_back(0x66);write("tests/ym.vgm",b);
    // PCM-only, alternating sample nibbles, right only, stream commands 90/91/92/95.
    b.resize(192);put(b,0x1c,0);b.push_back(0x67);b.push_back(0x66);b.push_back(4);unsigned n=2048;for(int i=0;i<4;++i)b.push_back(n>>(i*8));for(unsigned i=0;i<n;++i)b.push_back(i%2?0x17:0x9f);
    unsigned char stream[]={0x90,0,0x17,0,1,0x91,0,4,1,0,0x92,0,0x85,0x1e,0,0};b.insert(b.end(),stream,stream+sizeof stream);reg(b,0xb7,2,2);reg(b,0xb7,0,2);b.push_back(0x95);b.push_back(0);b.push_back(0);b.push_back(0);b.push_back(1);wait(b,65535);b.push_back(0x94);b.push_back(0);reg(b,0xb7,0,1);b.push_back(0x66);write("tests/pcm.vgm",b);
    // Loop back to streamed playback while retaining chip state.
    unsigned target=192+7+2048+sizeof stream+3;put(b,0x1c,target-0x1c);put(b,0x20,44100);write("tests/loop.vgm",b);
    b.pop_back();write("tests/truncated.vgm",b);
    b.resize(192);put(b,0x30,0x40000000U|4000000);b.push_back(0x66);write("tests/dual.vgm",b);
}
static std::vector<short> render(const char* file,unsigned rate,unsigned block,unsigned limit,bool loop,bool meters){const char* err=0;X68Engine* e=x68_engine_open(file,rate,"jarek",0,&err);if(err)fprintf(stderr,"%s: %s\n",file,err);check(e!=0,"load");x68_engine_loop(e,loop);
    std::vector<short> out;std::vector<short> buf(block*2);unsigned mask=0,pcm=0;
    while(out.size()/2<limit){unsigned n=limit-out.size()/2;if(n>block)n=block;unsigned got=x68_engine_render(e,&buf[0],n);if(x68_engine_error(e))fprintf(stderr,"%s\n",x68_engine_error(e));check(!x68_engine_error(e),"render");if(!got)break;out.insert(out.end(),buf.begin(),buf.begin()+got*2);
        if(meters){unsigned m,p;x68_engine_activity(e,&m,&p);mask|=m;pcm|=p;}
    }
    check(x68_engine_restart(e)!=0,"restart");unsigned want=block;if(want>out.size()/2)want=out.size()/2;unsigned got=x68_engine_render(e,&buf[0],want);check(got==want&&!memcmp(&out[0],&buf[0],got*4),"restart PCM");
    x68_engine_close(e);return out;
}
static void isolation(const std::vector<short>& a,bool left){unsigned audible=0;for(unsigned i=0;i<a.size();i+=2){check(a[i+(left?1:0)]==0,"stereo isolation");if(a[i+(left?0:1)])++audible;}check(audible>100,"audible");}
static void lamps(){int left[256],right[256];for(unsigned ch=0;ch<8;++ch){void* c=x68_ym_create(4000000,22050);check(c!=0,"YM allocation");x68_ym_write(c,0x20+ch,0xc7);x68_ym_write(c,0x28+ch,0x4a);for(unsigned op=0;op<4;++op){unsigned r=ch+op*8;x68_ym_write(c,0x40+r,1);x68_ym_write(c,0x60+r,0x28);x68_ym_write(c,0x80+r,0x1f);x68_ym_write(c,0xe0+r,0x0f);}x68_ym_write(c,8,0x78|ch);x68_ym_render(c,256,left,right);check(x68_ym_activity(c)==(1U<<ch),"eight carrier activity masks");x68_ym_close(c);}}
static void malformed(){std::vector<unsigned char> b(192,0);memcpy(&b[0],"Vgm ",4);put(b,8,0x161);put(b,0x34,192-0x34);put(b,0x30,4000000);put(b,0x90,8000000);b[0x94]=6;
    const unsigned char bad[][4]={{0x55,0,0,0},{0xb7,0x80,0,0},{0x67,0x66,0x44,0}};
    for(unsigned n=0;n<3;++n){std::vector<unsigned char> v=b;v.insert(v.end(),bad[n],bad[n]+4);wait(v,10);v.push_back(0x66);write("tests/bad.vgm",v);const char* err=0;X68Engine* e=x68_engine_open("tests/bad.vgm",22050,"jarek",0,&err);check(!e&&err,"unsupported command/second chip/compressed bank rejected");}
    unsigned char stream[]={0x90,0,0x17,0,1,0x91,0,4,1,0,0x92,0,0x85,0x1e,0,0,0x95,0,0xff,0xff,0};b.insert(b.end(),stream,stream+sizeof stream);wait(b,100);b.push_back(0x66);write("tests/bad-bank.vgm",b);const char* err=0;X68Engine* e=x68_engine_open("tests/bad-bank.vgm",22050,"jarek",0,&err);check(e&&!err,"deferred bank validation open");short out[256];x68_engine_render(e,out,128);check(x68_engine_error(e)!=0,"invalid bank safely rejected");x68_engine_close(e);
}
int main(int argc,char** argv){fixtures();lamps();malformed();unsigned rates[]={22050,44100,8000,11025,48000};for(unsigned r=0;r<5;++r){unsigned rate=rates[r];const char* files[]={"tests/ym.vgm","tests/pcm.vgm","tests/loop.vgm"};
    for(int f=0;f<3;++f){bool loop=f==2;unsigned limit=rate*(loop?3:5);std::vector<short> a=render(files[f],rate,4096,limit,loop,false);check(a==render(files[f],rate,123,limit,loop,true),"123 block/meter continuity");check(a==render(files[f],rate,1,limit,loop,false),"one-frame continuity");isolation(a,f==0);if(loop)check(a.size()==limit*2,"loop duration");printf("PASS %s %u Hz: restart, blocks, meters, stereo\n",files[f],rate);}}
    for(const char* path:{"tests/truncated.vgm","tests/dual.vgm"}){const char* err=0;X68Engine* e=x68_engine_open(path,22050,"jarek",0,&err);check(!e&&err,"bad file rejected");}
    for(int f=1;f<argc;++f)for(unsigned r=0;r<2;++r){unsigned rate=rates[r],limit=rate*65;std::vector<short> a=render(argv[f],rate,4096,limit,false,false);check(a==render(argv[f],rate,123,limit,false,true),"real file block identity");check(a.size()/2==(uint64_t)2636106*rate/44100,"Vampire exact duration");unsigned l=0,rr=0,clipped=0;int peak=0;for(unsigned i=0;i<a.size();i+=2){if(a[i])++l;if(a[i+1])++rr;for(int s=0;s<2;++s){int v=abs((int)a[i+s]);if(v>peak)peak=v;if(v>=32767)++clipped;}}printf("PASS real file %u Hz: frames=%u L=%u R=%u peak=%d clipped=%u\n",rate,(unsigned)a.size()/2,l,rr,peak,clipped);if(r==0){FILE* out=fopen("build/host/Vampire-Killer.pcm","wb");fwrite(&a[0],2,a.size(),out);fclose(out);}}
    if(argc>1){unsigned rate=22050,limit=rate*125;check(render(argv[1],rate,4096,limit,true,false)==render(argv[1],rate,123,limit,true,true),"real VGM loop continuity");}
    if(argc>2)check(render(argv[1],22050,4096,22050*65,false,false)==render(argv[2],22050,4096,22050*65,false,false),"compressed/raw equality");
    puts("PASS X68000 engine");
}
