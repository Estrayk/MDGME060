/* Channel isolation through the complete VGM engine. SPDX-License-Identifier: MIT */
#include "engine.h"
#include <vector>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void put32(std::vector<unsigned char> &v,unsigned p,unsigned n)
{ for(int i=0;i<4;++i) v[p+i]=(unsigned char)(n>>(i*8)); }
static void reg(std::vector<unsigned char> &v,unsigned r,unsigned x)
{ v.push_back(0x52); v.push_back(r); v.push_back(x); }
static void wait2(std::vector<unsigned char> &v)
{ unsigned char w[]={0x61,0xff,0xff,0x61,0x89,0x58}; v.insert(v.end(),w,w+6); }
int main()
{
    std::vector<unsigned char> v(64,0);
    memcpy(&v[0],"Vgm ",4); put32(v,8,0x150); put32(v,0x34,12);
    put32(v,0x2c,7670454); put32(v,0x18,44100*6);
    reg(v,0x22,0); reg(v,0x27,0); reg(v,0x2b,0); reg(v,0xb0,7);
    for(int s=0;s<4;++s) {
        reg(v,0x30+s*4,1); reg(v,0x40+s*4,0x28); reg(v,0x50+s*4,0x1f);
        reg(v,0x60+s*4,0); reg(v,0x70+s*4,0); reg(v,0x80+s*4,0x0f);
    }
    reg(v,0xa4,0x22); reg(v,0xa0,0x69);
    reg(v,0xb4,0x80); reg(v,0x28,0xf0); wait2(v);
    reg(v,0xb4,0x40); wait2(v);
    reg(v,0xb4,0xc0); wait2(v);
    v.push_back(0x66); put32(v,4,v.size()-4);
    FILE *f=fopen("tests/stereo.vgm","wb"); if(!f) return 1;
    fwrite(&v[0],1,v.size(),f); fclose(f);
    const int rates[]={22050,32000,44100};
    for(int r=0;r<3;++r) for(int profile=0;profile<4;++profile) {
        Vgm_Emu emu;
        emu.disable_oversampling(profile==1);
        emu.performance_mode(profile>=2,profile==3?22050:0);
        if(emu.set_sample_rate(rates[r]) || load_vgm(emu,"tests/stereo.vgm") || emu.start_track(0)) return 2;
        std::vector<short> pcm(rates[r]*6*2);
        if(emu.play(pcm.size(),&pcm[0]) || emu.warning()) return 3;
        for(int stage=0;stage<3;++stage) {
            unsigned long left=0,right=0,unequal=0;
            // Measure well away from transitions/filter tails.
            for(int n=(stage*2*rates[r])+rates[r]/2;n<(stage*2+1)*rates[r];++n) {
                short l=pcm[n*2],rr=pcm[n*2+1];
                if(l) ++left; if(rr) ++right; if(l!=rr) ++unequal;
            }
            bool good=stage==0 ? left>100 && right==0 : stage==1 ? left==0 && right>100 : left>100 && right>100 && unequal==0;
            printf("%d Hz profile %d stage %d: L=%lu R=%lu %s\n",rates[r],profile,stage,left,right,good?"PASS":"FAIL");
            if(!good) return 4;
        }
    }
    puts("PASS: full FM engine produces LEFT ONLY, RIGHT ONLY, then BOTH.");
}
