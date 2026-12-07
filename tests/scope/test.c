/* Executes actual assembled 68060-compatible integer instructions in Musashi.
 * Host test only; not linked into the Amiga program. MIT. */
#include "m68k.h"
#include "blob.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static unsigned char mem[65536];static int running;
static void ck(int ok){if(!ok){fprintf(stderr,"FAIL scope ASM\n");exit(1);}}
static void range(unsigned a,unsigned n){ck(a<=sizeof mem-n);}
unsigned m68k_read_memory_8(unsigned a){range(a,1);return mem[a];}
unsigned m68k_read_memory_16(unsigned a){range(a,2);return (mem[a]<<8)|mem[a+1];}
unsigned m68k_read_memory_32(unsigned a){return (m68k_read_memory_16(a)<<16)|m68k_read_memory_16(a+2);}
static void writable(unsigned a,unsigned n){range(a,n);if(running)ck((a>=0x4000&&a+n<=0x4100)||(a>=0x4200&&a+n<=0x4300)||(a>=0x8ff0&&a+n<=0x9000));}
void m68k_write_memory_8(unsigned a,unsigned v){writable(a,1);mem[a]=v;}
void m68k_write_memory_16(unsigned a,unsigned v){writable(a,2);mem[a]=v>>8;mem[a+1]=v;}
void m68k_write_memory_32(unsigned a,unsigned v){writable(a,4);mem[a]=v>>24;mem[a+1]=v>>16;mem[a+2]=v>>8;mem[a+3]=v;}
static uint32_t seed=0x6060;static unsigned rnd(void){seed=seed*1664525+1013904223;return seed;}
int main(void){m68k_init();m68k_set_cpu_type(M68K_CPU_TYPE_68040);memcpy(mem+0x1000,scope_blob,sizeof scope_blob);m68k_write_memory_32(0x800,0x4e722700);
for(unsigned gain=0;gain<2;gain++)for(unsigned t=0;t<1000;t++){int xl=rnd()%512,xr=xl+74,y=rnd()%1024;for(unsigned i=0;i<1024;i++){unsigned s=t==0?0:t==1?0x7fff:t==2?0x8000:t==3?(i&1?0x8000:0x7fff):rnd();m68k_write_memory_16(0x2000+2*i,s);}
m68k_write_memory_32(0,0x9000);m68k_write_memory_32(4,0x1000+(gain?scope_gain_offset:0));m68k_pulse_reset();m68k_set_reg(M68K_REG_A7,0x9000);unsigned args[]={0x800,0x2000,0x4000,0x4200,xl,xr,y};for(unsigned i=0;i<7;i++)m68k_write_memory_32(0x9000+4*i,args[i]);
for(unsigned i=2;i<8;i++)m68k_set_reg((m68k_register_t)(M68K_REG_D0+i),0xd00d0000+i);for(unsigned i=2;i<7;i++)m68k_set_reg((m68k_register_t)(M68K_REG_A0+i),0xa00a0000+i);
running=1;m68k_execute(100000);running=0;ck(m68k_get_reg(0,M68K_REG_PC)==0x804);ck(m68k_get_reg(0,M68K_REG_A7)==0x9004);
for(unsigned i=2;i<8;i++)ck(m68k_get_reg(0,(m68k_register_t)(M68K_REG_D0+i))==0xd00d0000+i);for(unsigned i=2;i<7;i++)ck(m68k_get_reg(0,(m68k_register_t)(M68K_REG_A0+i))==0xa00a0000+i);
for(unsigned c=0;c<2;c++)for(unsigned i=0;i<64;i++){unsigned a=(c?0x4200:0x4000)+i*4;int sample=(int16_t)m68k_read_memory_16(0x2000+i*32+c*2);int product=sample*(gain?64:32);int shift=product>=0?product/65536:-((-product+65535)/65536);if(shift>15)shift=15;if(shift< -16)shift=-16;ck(m68k_read_memory_16(a)==(unsigned)((c?xr:xl)+i));ck(m68k_read_memory_16(a+2)==(unsigned)(y+15-shift));}}
printf("PASS actual ASM: 2000 blocks, 256000 XY points, normal and clipped 2x, extrema/random/zero, write bounds, C ABI registers\n");return 0;}
