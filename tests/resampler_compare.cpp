/* Differential FIR test against 0.5. SPDX-License-Identifier: MIT */
#include "Fir_Resampler.h"
#undef FIR_RESAMPLER_H
#define Fir_Resampler Reference_Fir_Resampler
#define Fir_Resampler_ Reference_Fir_Resampler_
#include "reference/Fir_Resampler.h"
#undef Fir_Resampler
#undef Fir_Resampler_
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static void check(bool ok,const char *s)
{ if(!ok){fprintf(stderr,"FAIL FIR: %s\n",s);exit(1);} }
static unsigned random_value=1;
static short noise()
{ random_value=random_value*1664525u+1013904223u;return (short)(random_value>>16); }
template<int width> static void compare(double ratio,double gain)
{
    Fir_Resampler<width> current;
    Reference_Fir_Resampler<width> reference;
    check(current.time_ratio(ratio,0.990,gain)==reference.time_ratio(ratio,0.990,gain),"ratio");
    check(!current.buffer_size(4096) && !reference.buffer_size(4096),"allocation");
    short a[4096],b[4096];
    for(int block=0;block<128;++block) {
        for(int i=0;i<64;++i) {
            short s=block<4 ? (short)(i&1?32767:-32768) : noise();
            current.buffer()[i]=reference.buffer()[i]=s;
        }
        current.write(64);reference.write(64);
        int requested=block%4==0?2:block%4==1?18:block%4==2?128:4096;
        do {
            int na=current.read(a,requested),nb=reference.read(b,requested);
            check(na==nb,"output length");
            check(!memcmp(a,b,na*sizeof(short)),"PCM differs");
            check(current.written()==reference.written(),"remaining samples");
            if(!na)break;
            requested=4096;
        }while(true);
        if(block==63){current.clear();reference.clear();}
    }
    printf("PASS FIR %d taps ratio %.6f gain %.2f\n",width,ratio,gain);
}
template<class R> static double timing()
{
    R r;r.time_ratio(1.5,0.990,1.5);r.buffer_size(4096);
    short out[2048];
    clock_t begin=clock();
    for(int block=0;block<16000;++block) {
        for(int i=0;i<1536;++i)r.buffer()[i]=(short)(i*37+block);
        r.write(1536);
        r.read(out,1024);
        while(r.read(out,2048)){}
    }
    return (double)(clock()-begin)/CLOCKS_PER_SEC;
}
int main()
{
    double ratios[]={0.5,0.75,1.0,1.125,1.5,2.0,2.4158,3.0};
    for(int i=0;i<8;++i)for(int g=0;g<2;++g) {
        compare<12>(ratios[i],g?1.5:0.75);
        compare<4>(ratios[i],g?1.5:0.75);
    }
    printf("PC-only FIR benchmark: reference %.3fs; current %.3fs\n",
        timing<Reference_Fir_Resampler<12> >(),timing<Fir_Resampler<12> >());
}
