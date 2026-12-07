/* Engine-level differential test for the OPL2 cores: random single-YM3812
 * VGM songs (and any given D00/RAD/HSC/VGM files) rendered through
 * opl_engine with "fmopl" and "claude060".
 *   opl060_engine_compare N seed [files]
 * SPDX-License-Identifier: MIT */
#include "opl_engine.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <vector>
typedef std::vector<unsigned char> Bytes;
static unsigned rs;
static unsigned rnd(){rs=rs*1103515245u+12345u;return (rs>>16)&0x7fff;}
static unsigned rn(unsigned n){return (unsigned)((((unsigned long)rnd()<<15)|rnd())%n);}
static void u32(Bytes& b,unsigned p,unsigned v){for(int i=0;i<4;i++)b[p+i]=(unsigned char)(v>>(8*i));}
static unsigned long long frames,audible;
static const int slot_off[18]={0,1,2,3,4,5,8,9,10,11,12,13,16,17,18,19,20,21};
static Bytes song(){
    Bytes b(0x80,0);memcpy(&b[0],"Vgm ",4);u32(b,8,0x151);u32(b,0x34,0x80-0x34);
    u32(b,0x50,rn(4)?3579545:3600000);
    b.push_back(0x5a);b.push_back(1);b.push_back(0x20);
    unsigned loop=0,ev=300+rn(2000);
    for(unsigned e=0;e<ev;e++){
        if(e==ev/4)loop=(unsigned)b.size();
        unsigned k=rn(100),ch=rn(9),s=slot_off[rn(18)],r,v=rn(256);
        if(k<55){
            unsigned t=rn(10);
            if(t==0){r=0xb0+ch;v=(rn(2)<<5)|rn(32);}else if(t==1)r=0xa0+ch;else if(t==2){r=0x40+s;}
            else if(t==3)r=0x60+s;else if(t==4)r=0x80+s;else if(t==5)r=0x20+s;else if(t==6){r=0xe0+s;v&=3;}
            else if(t==7)r=0xc0+ch;else if(t==8)r=0xbd;else r=rn(2)?0xb0+ch:0x40+s;
            b.push_back(0x5a);b.push_back((unsigned char)r);b.push_back((unsigned char)v);
        }else if(k<75)b.push_back((unsigned char)(0x70|rn(16)));
        else if(k<85)b.push_back(rn(2)?0x62:0x63);
        else{unsigned n=rn(3)?rn(4000):rn(40000);b.push_back(0x61);b.push_back((unsigned char)n);b.push_back((unsigned char)(n>>8));}
    }
    b.push_back(0x66);u32(b,4,(unsigned)b.size()-4);u32(b,0x1c,loop-0x1c);
    return b;
}
static int compare(const char* path,unsigned c){
    static const unsigned rates[]={8000,11025,22050,32000,44100,48000};
    unsigned rate=rates[rn(6)];
    const char* ea=0;const char* eb=0;
    OplEngine* a=opl_engine_open(path,rate,"fmopl",0,&ea);
    if(!a){fprintf(stderr,"%s: %s\n",path,ea);return 1;}
    unsigned subs=opl_engine_subsongs(a),sub=subs>1?rn(subs):0;
    if(sub){opl_engine_close(a);a=opl_engine_open(path,rate,"fmopl",sub,&ea);}
    OplEngine* b=opl_engine_open(path,rate,"claude060",sub,&eb);
    if(!a||!b){fprintf(stderr,"open failed %s\n",path);return 2;}
    std::vector<short> pa(8192),pb(8192);
    unsigned total=20000+rn(300000);
    for(unsigned done=0;done<total;){
        unsigned n=1+rn(4096),seed=rnd();
        srand(seed);unsigned ga=opl_engine_render(a,&pa[0],n);
        srand(seed);unsigned gb=opl_engine_render(b,&pb[0],n);
        if(ga!=gb||memcmp(&pa[0],&pb[0],ga*4)){
            for(unsigned i=0;i<ga*2;i++)if(pa[i]!=pb[i]){fprintf(stderr,"%s case %u frame %u: %d %d\n",path,c,done+i/2,pa[i],pb[i]);break;}
            fprintf(stderr,"FAIL %s (got %u/%u)\n",path,ga,gb);exit(1);
        }
        unsigned m1,d1,m2,d2;int r1,r2;opl_engine_activity(a,&m1,&d1,&r1);opl_engine_activity(b,&m2,&d2,&r2);
        if(m1!=m2||d1!=d2||r1!=r2){fprintf(stderr,"FAIL activity %s\n",path);exit(1);}
        for(unsigned i=0;i<ga;i++)audible+=pa[2*i]!=0;
        frames+=ga;done+=ga?ga:n;
        if(!ga){if(rn(2)){opl_engine_restart(a);opl_engine_restart(b);}else break;}
    }
    opl_engine_close(a);opl_engine_close(b);return 0;
}
int main(int argc,char** argv){
    if(argc<3){fprintf(stderr,"usage: opl060_engine_compare N seed [files]\n");return 20;}
    unsigned n=(unsigned)atoi(argv[1]);rs=(unsigned)atoi(argv[2]);
    for(int f=3;f<argc;f++)if(compare(argv[f],0))return 1;
    for(unsigned c=0;c<n;c++){
        Bytes b=song();char path[64];snprintf(path,sizeof path,"opl060_cmp_%u.vgm",rs&0xffff);
        FILE* f=fopen(path,"wb");fwrite(&b[0],1,b.size(),f);fclose(f);
        int r=compare(path,c);remove(path);if(r)return 1;
    }
    printf("PASS engine: %u songs + %d files, %llu frames identical (%llu not silent)\n",n,argc-3,frames,audible);
    return 0;
}
