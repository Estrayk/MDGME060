/* Host-only execution of the actual Amiga-assembled FIR instructions. MIT.
 * This verifies arithmetic/state/ABI, not MC68060 cycle timing. */
#include "m68k.h"
#include "md_asm_blob.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static unsigned char mem[2097152];
static unsigned testno;static int running;
static void ck(int ok,const char*s){if(!ok){fprintf(stderr,"FAIL FIR ASM case %u: %s\n",testno,s);exit(1);}}
static void range(unsigned a,unsigned n){ck(a<=sizeof mem-n,"address range");}
unsigned m68k_read_memory_8(unsigned a){range(a,1);return mem[a];}
unsigned m68k_read_memory_16(unsigned a){range(a,2);return (mem[a]<<8)|mem[a+1];}
unsigned m68k_read_memory_32(unsigned a){return (m68k_read_memory_16(a)<<16)|m68k_read_memory_16(a+2);}
static void writable(unsigned a,unsigned n){range(a,n);if(running)ck((a>=0x10000&&a+n<=0x1002c)||(a>=0x40000&&a+n<=0x41000)||(a>=0x1df000&&a+n<=0x1e0000),"write bounds");}
void m68k_write_memory_8(unsigned a,unsigned v){writable(a,1);mem[a]=v;}
void m68k_write_memory_16(unsigned a,unsigned v){writable(a,2);mem[a]=v>>8;mem[a+1]=v;}
void m68k_write_memory_32(unsigned a,unsigned v){writable(a,4);mem[a]=v>>24;mem[a+1]=v>>16;mem[a+2]=v>>8;mem[a+3]=v;}
static uint32_t rng=0x6060;static unsigned rnd(void){rng=rng*1664525+1013904223;return rng;}
static int16_t sh15(uint32_t x){int32_t v=(int32_t)x;return (int16_t)(v>=0?v/32768:-((-(int64_t)v+32767)/32768));}
int main(void){
 unsigned total=0;m68k_init();m68k_set_cpu_type(M68K_CPU_TYPE_68040);
 memcpy(mem+0x1000,md_asm_blob,sizeof md_asm_blob);m68k_write_memory_32(0x800,0x4e722700);
 for(testno=0;testno<4000;testno++){
  unsigned w=(testno&1)?4:12,res=1+rnd()%31,remain=1+rnd()%res;
  unsigned in=0x30000,end=in+4*(rnd()%100),out=0x40000;
  unsigned imp0=0x50000,imp=imp0+2*w*(res-remain),skip=rnd(),step=4*(rnd()%4),bits=rnd();
  int count=(int)(rnd()%120);unsigned expected[11]={in,end,out,(unsigned)count,imp,remain,skip,step,imp0,bits,res};
  uint16_t output[256];unsigned nout=0;
  for(unsigned i=0;i<1024;i++){m68k_write_memory_16(0x30000+2*i,rnd());m68k_write_memory_16(0x50000+2*i,rnd());}
  memset(mem+0x40000,0x5a,4096);
  do{
   if(--count<0)break;uint32_t l=0,r=0;
   for(unsigned i=0;i<w;i++){int c=(int16_t)m68k_read_memory_16(imp+2*i);l+=(uint32_t)(c*(int16_t)m68k_read_memory_16(in+4*i));r+=(uint32_t)(c*(int16_t)m68k_read_memory_16(in+4*i+2));}
   output[nout++]=(uint16_t)sh15(l);output[nout++]=(uint16_t)sh15(r);
   imp+=2*w;in+=4*(skip&1)+step;skip>>=1;
   if(!--remain){imp=imp0;skip=bits;remain=res;}
  }while(in<=end);
  for(unsigned i=0;i<11;i++)m68k_write_memory_32(0x10000+4*i,expected[i]);
  m68k_write_memory_32(0,0x1e0000);m68k_write_memory_32(4,0x1000+(w==12?md_fir12_offset:md_fir4_offset));m68k_pulse_reset();
  m68k_set_reg(M68K_REG_A7,0x1e0000);m68k_write_memory_32(0x1e0000,0x800);m68k_write_memory_32(0x1e0004,0x10000);
  for(unsigned i=2;i<8;i++)m68k_set_reg((m68k_register_t)(M68K_REG_D0+i),0xd00d0000+i);
  for(unsigned i=2;i<7;i++)m68k_set_reg((m68k_register_t)(M68K_REG_A0+i),0xa00a0000+i);
  running=1;m68k_execute(1000000);running=0;
  ck(m68k_get_reg(0,M68K_REG_PC)==0x804,"return PC");ck(m68k_get_reg(0,M68K_REG_A7)==0x1e0004,"stack ABI");
  for(unsigned i=2;i<8;i++)ck(m68k_get_reg(0,(m68k_register_t)(M68K_REG_D0+i))==0xd00d0000+i,"D register ABI");
  for(unsigned i=2;i<7;i++)ck(m68k_get_reg(0,(m68k_register_t)(M68K_REG_A0+i))==0xa00a0000+i,"A register ABI");
  for(unsigned i=0;i<nout;i++)ck(m68k_read_memory_16(0x40000+2*i)==output[i],"output sample");
  ck(m68k_read_memory_16(0x40000+2*nout)==0x5a5a,"output end guard");
  expected[0]=in;expected[2]=out+2*nout;expected[3]=(unsigned)count;expected[4]=imp;expected[5]=remain;expected[6]=skip;
  for(unsigned i=0;i<11;i++)ck(m68k_read_memory_32(0x10000+4*i)==expected[i],"state update");total+=nout/2;
 }
 printf("PASS actual FIR ASM: 4000 blocks, %u stereo frames, 4/12 taps, random/extreme samples, state, bounds, C ABI\n",total);return 0;
}
