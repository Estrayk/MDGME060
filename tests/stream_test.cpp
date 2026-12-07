/* Native DAC streams vs ordinary timed YM2612 writes. SPDX-License-Identifier: MIT */
#include "engine.h"
#include <vector>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
typedef std::vector<unsigned char> Bytes;
static void check(bool ok,const char *s){if(!ok){fprintf(stderr,"FAIL stream: %s\n",s);exit(1);}}
static void u32(Bytes &b,unsigned long n){for(int i=0;i<4;++i)b.push_back(n>>(i*8));}
static void set32(Bytes &b,unsigned p,unsigned long n){for(int i=0;i<4;++i)b[p+i]=n>>(i*8);}
static void write(Bytes &b,unsigned r,unsigned v){b.push_back(0x52);b.push_back(r);b.push_back(v);}
static void wait(Bytes &b,unsigned n){while(n){unsigned k=n>65535?65535:n;b.push_back(0x61);b.push_back(k);b.push_back(k>>8);n-=k;}}
static Bytes header(){Bytes b(64,0);memcpy(&b[0],"Vgm ",4);set32(b,8,0x160);set32(b,0x34,12);set32(b,0x2c,7670454);return b;}
static void bank(Bytes &b,const Bytes &sample){b.push_back(0x67);b.push_back(0x66);b.push_back(0);u32(b,sample.size());b.insert(b.end(),sample.begin(),sample.end());}
static void native_start(Bytes &b,unsigned freq,unsigned block){b.push_back(0x92);b.push_back(0);u32(b,freq);b.push_back(0x95);b.push_back(0);b.push_back(block);b.push_back(0);b.push_back(0);}
static void plain_segment(Bytes &b,const Bytes &sample,unsigned freq,unsigned ticks)
{
    unsigned last=0;
    for(unsigned n=0;n<sample.size();++n){unsigned tick=((unsigned long)n*44100+freq-1)/freq;if(tick>=ticks)break;wait(b,tick-last);write(b,0x2a,sample[n]);last=tick;}
    wait(b,ticks-last);
}
static void save(const char *name,Bytes &b,unsigned loop,unsigned samples)
{b.push_back(0x66);set32(b,4,b.size()-4);set32(b,0x18,samples);if(loop){set32(b,0x1c,loop-0x1c);set32(b,0x20,samples);}FILE *f=fopen(name,"wb");check(f!=NULL,"create fixture");check(fwrite(&b[0],1,b.size(),f)==b.size(),"write fixture");fclose(f);}
static std::vector<short> render(const char *file,int rate,int fast,int seconds,int block)
{
    Vgm_Emu emu;emu.performance_mode(fast!=0);
    emu.ignore_silence(true);
    const char *err=emu.set_sample_rate(rate);if(!err)err=load_vgm(emu,file);if(!err)err=emu.start_track(0);
    if(err)fprintf(stderr,"%s: %s\n",file,err);check(!err,"load/start");
    std::vector<short> out(rate*seconds*2);
    for(unsigned p=0;p<out.size();){unsigned n=out.size()-p;if(n>(unsigned)block*2)n=block*2;check(!emu.play(n,&out[p]),"render");const char *w=emu.warning();if(w)fprintf(stderr,"%s\n",w);check(!w,"warning");p+=n;}
    return out;
}
int main()
{
    Bytes sample[2];for(unsigned i=0;i<50000;++i)sample[0].push_back(80+(i*7)%97);for(unsigned i=0;i<17333;++i)sample[1].push_back(88+(i*11)%81);
    Bytes modern=header(),plain=header();bank(modern,sample[0]);bank(modern,sample[1]);
    unsigned char setup[]={0x90,0,2,0,0x2a,0x91,0,0,1,0};modern.insert(modern.end(),setup,setup+10);
    write(modern,0x2b,0x80);write(plain,0x2b,0x80);
    unsigned loop=modern.size();
    for(int repeat=0;repeat<2;++repeat){
        if(!repeat){native_start(modern,32000,0);wait(modern,88200);native_start(modern,16000,1);wait(modern,44100);modern.push_back(0x94);modern.push_back(0xff);wait(modern,11025);native_start(modern,32000,0);wait(modern,33075);}
        plain_segment(plain,sample[0],32000,88200);plain_segment(plain,sample[1],16000,44100);wait(plain,11025);plain_segment(plain,sample[0],32000,33075);
    }
    save("tests/stream-native.vgm",modern,loop,176400);save("tests/stream-plain.vgm",plain,0,352800);
    for(int r=0;r<2;++r)for(int fast=0;fast<2;++fast){int rate=r?44100:22050;std::vector<short> a=render("tests/stream-native.vgm",rate,fast,8,123);std::vector<short>b=render("tests/stream-plain.vgm",rate,fast,8,2048);if(a!=b){for(unsigned i=0;i<a.size();++i)if(a[i]!=b[i]){fprintf(stderr,"Mismatch at frame %u (%.6f s), native %d plain %d\n",i/2,(i/2)/(double)rate,a[i],b[i]);break;}}check(a==b,"native streams differ from timed DAC writes across loops");check(a==render("tests/stream-native.vgm",rate,fast,8,8192),"block-size continuity");printf("PASS streams %d Hz fast=%d: timed writes, 34ms..1.5s waits, restart/stop, loop and block continuity\n",rate,fast);}
    Bytes bad=header();bad.insert(bad.end(),setup,setup+10);native_start(bad,32000,12);bad.push_back(0x66);check(validate_vgm(&bad[0],bad.size())!=NULL,"invalid block ID rejected");
    puts("PASS native stream validation");
}
