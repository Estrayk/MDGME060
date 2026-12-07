/* Differential corpus and six-voice synthesis benchmark. SPDX-License-Identifier: MIT */
#include "Ym2612_Emu.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static void setup(Ym2612_Emu &ym, int algorithm, int lfo, int ssg)
{
    ym.reset();
    ym.write0(0x22, lfo ? 0x0f : 0);
    for (int c=0;c<6;++c) {
        int port=c/3, ch=c%3;
        for(int s=0;s<4;++s) {
            int offset=ch+s*4;
            int reg[]={0x30,0x40,0x50,0x60,0x70,0x80,0x90};
            int val[]={1+s,0x15+c*3,0x1f,(lfo>=2 ? 0x80:0)|7,3,0x46,(s==3 ? ssg:0)};
            for(int r=0;r<7;++r) {
                if(port) ym.write1(reg[r]+offset,val[r]);
                else ym.write0(reg[r]+offset,val[r]);
            }
        }
        int pan = c%3==0 ? 0x80 : c%3==1 ? 0x40 : 0xc0;
        int mod = lfo==1 ? 7 : lfo==2 ? 0x30 : lfo==3 ? 0x37 : 0;
        if(port) {
            ym.write1(0xb0+ch,algorithm|0x28); ym.write1(0xb4+ch,pan|mod);
            ym.write1(0xa4+ch,0x22+c); ym.write1(0xa0+ch,0x60+c*17);
        } else {
            ym.write0(0xb0+ch,algorithm|0x28); ym.write0(0xb4+ch,pan|mod);
            ym.write0(0xa4+ch,0x22+c); ym.write0(0xa0+ch,0x60+c*17);
        }
        ym.write0(0x28,0xf0|ch|(port?4:0));
    }
}
int main(int argc,char **argv)
{
    if(argc!=2) return 1;
    FILE *out=fopen(argv[1],"wb"); if(!out) return 1;
    short pcm[512*2];
    const long rates[]={11025,22050,33075,44100,53267,66150};
    for(int r=0;r<6;++r) for(int a=0;a<8;++a) for(int lfo=0;lfo<4;++lfo) for(int ssg=0;ssg<16;++ssg) {
        Ym2612_Emu ym;
        if(ym.set_rate(rates[r],7670454)) return 2;
        setup(ym,a,lfo,ssg);
        for(int block=0;block<12;++block) {
            if(block==2) for(int c=0;c<6;++c) for(int s=0;s<4;++s) {
                int reg=0x60+c%3+s*4;
                int am=lfo>=2?0x80:0;
                if(c<3){ym.write0(reg,am);ym.write0(reg+0x10,0);}
                else {ym.write1(reg,am);ym.write1(reg+0x10,0);}
            }
            if(block==3) ym.write0(0x22,0);
            // Exercise dispatch changes between ordinary and SSG envelopes.
            if(block==4 || block==6) for(int c=0;c<6;++c) {
                int reg=0x90+c%3+12;
                int val=block==4 ? 0x0e : ssg;
                if(c<3) ym.write0(reg,val); else ym.write1(reg,val);
            }
            if(block==5) ym.write0(0x22,0x0b);
            if(block==7) ym.write0(0x28,0);
            if(block==8) ym.write0(0x28,0xf0);
            if(block==9) ym.write1(0xb6,0xc0);
            memset(pcm,0,sizeof(pcm)); ym.run(512,pcm);
            if(fwrite(pcm,sizeof(pcm),1,out)!=1) return 3;
        }
    }
    fclose(out);
    for(int mode=0;mode<2;++mode) {
        Ym2612_Emu ym; ym.set_rate(33075,7670454); setup(ym,4,mode?3:0,0);
        // Keep all operators audible throughout the timed run, with no decay.
        for(int c=0;c<6;++c) for(int s=0;s<4;++s) {
            int reg=0x60+c%3+s*4;
            if(c<3) { ym.write0(reg,mode?0x80:0); ym.write0(reg+0x10,0); }
            else { ym.write1(reg,mode?0x80:0); ym.write1(reg+0x10,0); }
        }
        unsigned long checksum=0;
        clock_t start=clock();
        for(int i=0;i<4096;++i) {
            memset(pcm,0,sizeof(pcm)); ym.run(512,pcm);
            checksum+=(unsigned short)pcm[0];
            if(!(i%32)) for(int c=0;c<3;++c) {ym.write0(0x28,0xf0|c);ym.write0(0x28,0xf4|c);}
        }
        printf("Six voices, LFO %s: %.3f seconds, checksum %lu\n",mode?"on":"off",
            (double)(clock()-start)/CLOCKS_PER_SEC,checksum);
    }
    return 0;
}
