/* Header padding repair must not hide unknown music commands. */
#include "engine.h"
#include <vector>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static void check(bool ok,const char *s){if(!ok){fprintf(stderr,"FAIL header: %s\n",s);exit(1);}}
static void put(std::vector<unsigned char>&b,unsigned p,unsigned long n){for(int i=0;i<4;++i)b[p+i]=n>>(8*i);}
static unsigned long get(const std::vector<unsigned char>&b,unsigned p){return (unsigned long)b[p]|((unsigned long)b[p+1]<<8)|((unsigned long)b[p+2]<<16)|((unsigned long)b[p+3]<<24);}
int main()
{
    const unsigned pads[]={0,4,8,12,32,256};
    for(unsigned k=0;k<sizeof(pads)/sizeof(pads[0]);++k){
        unsigned pad=pads[k];std::vector<unsigned char>b(64+pad,0);
        memcpy(&b[0],"Vgm ",4);put(b,8,0x150);put(b,0x34,12);
        put(b,0x0c,3579545);put(b,0x1c,64+pad-0x1c);
        unsigned char commands[]={0x50,0x90,0x61,0x44,0xac,0x66};b.insert(b.end(),commands,commands+6);
        unsigned gd3=b.size();put(b,0x14,gd3-0x14);
        unsigned char tag[]={'G','d','3',' ',0,1,0,0,22,0,0,0};b.insert(b.end(),tag,tag+12);b.resize(b.size()+22,0);put(b,4,b.size()-4);
        unsigned repaired=999;check(!normalize_vgm(&b[0],b.size(),&repaired),"normalize padding");
        check(repaired==pad && get(b,0x34)==12+pad,"correct music offset");
        check(get(b,0x1c)==64+pad-0x1c && get(b,0x14)==gd3-0x14,"loop and GD3 offsets preserved");
        check(!memcmp(&b[64+pad],commands,6),"music bytes untouched");
        b[66+pad]=0;check(normalize_vgm(&b[0],b.size())!=NULL,"zero inside music rejected");
    }
    std::vector<unsigned char>b(70,0);memcpy(&b[0],"Vgm ",4);put(b,8,0x150);put(b,0x34,0xfffffff0UL);
    check(normalize_vgm(&b[0],b.size())!=NULL,"out-of-range offset rejected");
    puts("PASS header repair: 0/4/8/12/32/256-byte padding; loop/GD3/music preserved; bad offsets and internal zero rejected.");
}
