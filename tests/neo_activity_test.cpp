#include "neo_core.h"
#include <stdio.h>
#include <stdlib.h>
static void ck(int ok){if(!ok){puts("FAIL individual Neo channel indicator");exit(1);}}
int main(){void*c=neo_core_open(8000000,22050,384,384);ck(c!=0);int l[64],r[64];unsigned a,b;
for(unsigned i=0;i<14;i++){neo_core_reset(c);
if(i<4){unsigned ch=(i&1)+1,port=i/2;neo_core_write(c,port,0xb0+ch,7);neo_core_write(c,port,0xb4+ch,0xc0);neo_core_write(c,port,0xa0+ch,0x69);neo_core_write(c,port,0xa4+ch,0x22);for(unsigned op=0;op<4;op++){neo_core_write(c,port,0x30+op*4+ch,1);neo_core_write(c,port,0x40+op*4+ch,0x28);neo_core_write(c,port,0x50+op*4+ch,31);neo_core_write(c,port,0x80+op*4+ch,15);}neo_core_write(c,0,0x28,0xf0|ch|(port?4:0));}
else if(i<7){unsigned ch=i-4;neo_core_write(c,0,ch*2,100);neo_core_write(c,0,7,0x3f&~(1<<ch));neo_core_write(c,0,8+ch,15);}
else if(i<13){unsigned ch=i-7;neo_core_write(c,1,1,63);neo_core_write(c,1,8+ch,0xdf);neo_core_write(c,1,0x10+ch,0);neo_core_write(c,1,0x18+ch,0);neo_core_write(c,1,0x20+ch,0);neo_core_write(c,1,0x28+ch,0);neo_core_write(c,1,0,1<<ch);}
else {neo_core_write(c,0,0x11,0xc0);neo_core_write(c,0,0x12,0);neo_core_write(c,0,0x13,0);neo_core_write(c,0,0x14,0);neo_core_write(c,0,0x15,0);neo_core_write(c,0,0x19,255);neo_core_write(c,0,0x1a,255);neo_core_write(c,0,0x1b,255);neo_core_write(c,0,0x10,0x80);}
neo_core_render(c,64,l,r);neo_core_activity(c,&a,&b);if(a!=(i<7?1U<<i:0)||b!=(i>=7?1U<<(i-7):0)){printf("channel%u top%u bottom%u\n",i,a,b);ck(0);}}
neo_core_close(c);puts("PASS all14 independent indicator mappings");}
