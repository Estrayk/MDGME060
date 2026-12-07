/* Bounded single-YM2610 VGM/VGZ adapter. MIT. */
#include "neo_engine.h"
#include "neo_core.h"
#include "neo060.h"
#include <zlib.h>
#include <stdint.h>
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <new>
#include <math.h>
#ifdef MD_NEO_FIXED_CORE
#define NEO_CORE_FIELD static const bool c060 = MD_NEO_FIXED_CORE
#define NEO_CORE_INIT
#define NEO_CORE_ASSIGN(e,v) ((void)0)
#define NEO_CORE_ACCEPT(v) ((v) == bool(MD_NEO_FIXED_CORE))
#else
#define NEO_CORE_FIELD bool c060
#define NEO_CORE_INIT ,c060(false)
#define NEO_CORE_ASSIGN(e,v) ((e)->c060=(v))
#define NEO_CORE_ACCEPT(v) true
#endif
struct NeoEngine{unsigned char*b;unsigned size,start,end,pos,loop,rate,clock,remain,remainder,rom[2],fmvol,ssgvol,gain;uint64_t ticks;void*chip;bool ended,repeat;NEO_CORE_FIELD;const char*problem;char title[256],author[256],game[256];NeoEngine():b(0),size(0),start(0),end(0),pos(0),loop(0),rate(0),clock(0),remain(0),remainder(0),ticks(0),chip(0),ended(false),repeat(false) NEO_CORE_INIT ,problem(0){rom[0]=rom[1]=0;fmvol=ssgvol=128;gain=65536;title[0]=author[0]=game[0]=0;}~NeoEngine(){if(c060)neo060_close((Neo060*)chip);else neo_core_close(chip);free(b);}};
// Core dispatch: "mame" (src/neo_core.c) or "claude060" (src/neo060.c).
static void core_reset(NeoEngine*e){if(e->c060)neo060_reset((Neo060*)e->chip);else neo_core_reset(e->chip);}
static void core_write(NeoEngine*e,unsigned p,unsigned r,unsigned v){if(e->c060)neo060_write((Neo060*)e->chip,p,r,v);else neo_core_write(e->chip,p,r,v);}
static void core_rom(NeoEngine*e,unsigned bank,unsigned at,unsigned len,const unsigned char*d){if(e->c060)neo060_rom((Neo060*)e->chip,bank,at,len,d);else neo_core_rom(e->chip,bank,at,len,d);}
static void core_render(NeoEngine*e,unsigned n,int*l,int*r){if(e->c060)neo060_render((Neo060*)e->chip,n,l,r);else neo_core_render(e->chip,n,l,r);}
static unsigned u32(const unsigned char*p){return (unsigned)p[0]|((unsigned)p[1]<<8)|((unsigned)p[2]<<16)|((unsigned)p[3]<<24);}
static unsigned u16(const unsigned char*p){return p[0]|(p[1]<<8);}
static void tag(NeoEngine*e,unsigned&p,unsigned end,char*out){unsigned n=0;while(p+1<end){unsigned c=u16(e->b+p);p+=2;if(!c)break;if(out&&n<255)out[n++]=c<128?c:'?';}if(out)out[n]=0;}
static const char*load(NeoEngine*e,const char*path){gzFile f=gzopen(path,"rb");if(!f)return "Cannot open VGM/VGZ";unsigned cap=0;unsigned char block[16384];int n;const char*err=0;while((n=gzread(f,block,sizeof block))>0){if((unsigned)n>64*1024*1024-e->size){err="VGM exceeds 64 MiB decompressed limit";break;}unsigned need=e->size+n;if(need>cap){unsigned next=cap?cap*2:65536;while(next<need)next*=2;void*p=realloc(e->b,next);if(!p){err="Not enough memory for VGM";break;}e->b=(unsigned char*)p;cap=next;}memcpy(e->b+e->size,block,n);e->size+=n;}int closed=gzclose(f);if(err)return err;if(n<0||closed!=Z_OK)return "Damaged gzip data";
const unsigned char*b=e->b;if(e->size<0x50||memcmp(b,"Vgm ",4))return "Invalid VGM header";unsigned version=u32(b+8);if(version<0x151)return "YM2610 requires VGM 1.51 or later";unsigned off=u32(b+0x34);if(off>e->size-0x34)return "Invalid data offset";e->start=off?off+0x34:0x40;if(e->start<0x50||e->start>=e->size)return "YM2610 header missing";unsigned eof=u32(b+4);if(eof&&(eof>e->size-4||eof+4<=e->start))return "Invalid EOF";e->end=eof?eof+4:e->size;e->clock=u32(b+0x4c);if(!e->clock||(e->clock&0xc0000000U)||e->clock>20000000)return "One standard YM2610 required; dual/YM2610B unsupported";
unsigned hdrend=e->start,extra=0;
if(version>=0x170 && hdrend>=0xc0 && u32(b+0xbc)){
unsigned rel=u32(b+0xbc);if(rel>e->start-0xbc)return "Invalid extra header offset";
extra=0xbc+rel;if(extra<0xc0 || extra>e->start-4)return "Invalid extra header bounds";
hdrend=extra;unsigned len=u32(b+extra);if(len<4||len>e->start-extra)return "Invalid extra header length";
if(len>=8 && u32(b+extra+4))return "Extra-header dual chip clocks unsupported";
if(len>=12 && u32(b+extra+8)){
unsigned relvol=u32(b+extra+8);if(relvol>e->start-(extra+8))return "Invalid extra volume offset";
unsigned p=extra+8+relvol;if(p<extra+len || p>=e->start)return "Invalid extra volume bounds";
unsigned count=b[p++];if(count>(e->start-p)/4)return "Truncated extra volume table";
unsigned seen=0;for(unsigned i=0;i<count;i++,p+=4){unsigned type=b[p],flags=b[p+1],v=u16(b+p+2);
if((type!=0x08&&type!=0x88)||flags)return "Unsupported extra chip volume target";
unsigned bit=type==0x08?1:2;if(seen&bit)return "Duplicate extra chip volume";seen|=bit;
unsigned vol=(v&0x8000)?(128*(v&0x7fff)+128)/256:v;
if(type==0x08)e->fmvol=vol;else e->ssgvol=vol;
}}
}
const unsigned other[]={0x0c,0x10,0x2c,0x30,0x38,0x40,0x44,0x48,0x50,0x54,0x58,0x5c,0x60,0x64,0x68,0x6c,0x70,0x74,0x80,0x84,0x88,0x8c,0x90,0x98,0x9c,0xa0,0xa4,0xa8,0xac,0xb0,0xb4,0xb8,0xc0,0xc4,0xc8,0xcc,0xd0,0xd8,0xdc,0xe0,0xe4,0xe8,0xec,0xf0,0xf4,0xf8,0xfc};
for(unsigned i=0;i<sizeof other/sizeof *other;i++)if(other[i]+4<=hdrend&&u32(b+other[i]))return "Additional chips are not supported";
if(hdrend>0x7c){unsigned v=b[0x7c];int mod=v<=0xc0?(int)v:v==0xc1?-64:(int)v-256;e->gain=(unsigned)(pow(2.0,mod/32.0)*65536.0+0.5);}
e->loop=u32(b+0x1c);if(e->loop){if(e->loop>e->end-0x1c)return "Bad loop offset";e->loop+=0x1c;if(e->loop<e->start||e->loop>=e->end)return "Bad loop target";}
uint64_t loop_ticks=0;bool loopok=!e->loop,ended=false;for(unsigned p=e->start;p<e->end;){if(p==e->loop){loopok=true;loop_ticks=e->ticks;}unsigned op=b[p++];if(op==0x58||op==0x59){if(e->end-p<2)return "Truncated YM2610 write";p+=2;}else if(op==0x61){if(e->end-p<2)return "Truncated wait";e->ticks+=u16(b+p);p+=2;}else if(op==0x62)e->ticks+=735;else if(op==0x63)e->ticks+=882;else if(op>=0x70&&op<=0x7f)e->ticks+=(op&15)+1;else if(op==0x67){if(e->end-p<6||b[p++]!=0x66)return "Bad data block";unsigned type=b[p++],len=u32(b+p);p+=4;if(len>e->end-p)return "Truncated ROM block";if((type!=0x82&&type!=0x83)||len<8)return "Only YM2610 ADPCM-A/B ROM blocks 82/83 supported";unsigned bank=type-0x82,sz=u32(b+p),at=u32(b+p+4);if(!sz||sz>16*1024*1024||at>sz||len-8>sz-at)return "ROM block outside 16 MiB bank bounds";if(e->rom[bank]&&e->rom[bank]!=sz)return "ROM size changes unsupported";e->rom[bank]=sz;p+=len;}else if(op==0x66){ended=true;break;}else return "Unsupported VGM command: YM2610 writes/waits/ROM blocks required";}
if(!ended||!loopok||!e->ticks||(e->loop&&loop_ticks==e->ticks))return "Missing end/wait or invalid loop boundary";
unsigned gd=u32(b+0x14);if(gd&&gd<=e->end-0x14){unsigned p=gd+0x14;if(e->end-p>=12&&!memcmp(b+p,"Gd3 ",4)){unsigned len=u32(b+p+8);p+=12;if(len<=e->end-p){unsigned end=p+len;tag(e,p,end,e->title);tag(e,p,end,0);tag(e,p,end,e->game);for(int i=0;i<3;i++)tag(e,p,end,0);tag(e,p,end,e->author);}}}
return 0;}
NeoEngine*neo_engine_open(const char*path,unsigned rate,const char*core,unsigned subsong,const char**error){const char*err=0;NeoEngine*e=new(std::nothrow)NeoEngine;if(!e)err="Not enough memory";else if(!path||!core||((strcmp(core,"mame")&&strcmp(core,"claude060"))||!NEO_CORE_ACCEPT(!strcmp(core,"claude060")))||subsong||rate<8000||rate>48000)err="Use core mame or claude060, subsong 1, 8000..48000 Hz";else{e->rate=rate;NEO_CORE_ASSIGN(e,!strcmp(core,"claude060"));err=load(e,path);if(!err){
if(e->c060){if(!neo060_tables_ok())err="YM2610 compact table self-check failed";else{e->chip=neo060_open(e->clock,rate,e->rom[0],e->rom[1]);if(!e->chip)err="Cannot allocate YM2610/SSG/sample banks";else{neo060_gain((Neo060*)e->chip,e->fmvol,e->ssgvol,e->gain);neo_engine_restart(e);}}}
else{e->chip=neo_core_open(e->clock,rate,e->rom[0],e->rom[1]);if(!e->chip)err="Cannot allocate YM2610/SSG/sample banks";else {neo_core_gain(e->chip,e->fmvol,e->ssgvol,e->gain);neo_engine_restart(e);}}}}if(err){delete e;e=0;}if(error)*error=err;return e;}
void neo_engine_close(NeoEngine*e){delete e;}const char*neo_engine_error(const NeoEngine*e){return e?e->problem:0;}
int neo_engine_restart(NeoEngine*e){if(!e||!e->chip)return 0;core_reset(e);e->pos=e->start;e->remain=e->remainder=0;e->ended=false;e->problem=0;return 1;}
void neo_engine_loop(NeoEngine*e,int on){if(e)e->repeat=on!=0;}
static bool events(NeoEngine*e){const unsigned char*b=e->b;unsigned budget=1000000;while(!e->remain&&!e->ended&&budget){--budget;unsigned op=b[e->pos++],t=0;if(op==0x58||op==0x59){unsigned r=b[e->pos++],v=b[e->pos++];core_write(e,op-0x58,r,v);}else if(op==0x67){e->pos++;unsigned bank=b[e->pos++]-0x82,len=u32(b+e->pos);e->pos+=4;unsigned at=u32(b+e->pos+4);core_rom(e,bank,at,len-8,b+e->pos+8);e->pos+=len;}else if(op==0x66){if(e->repeat){if(e->loop)e->pos=e->loop;else neo_engine_restart(e);}else e->ended=true;}else{if(op==0x61){t=u16(b+e->pos);e->pos+=2;}else if(op==0x62)t=735;else if(op==0x63)t=882;else t=(op&15)+1;uint32_t n=t*e->rate+e->remainder;e->remain=n/44100;e->remainder=n%44100;}}if(!budget&&!e->remain&&!e->ended){e->problem="Too many events without output";return false;}return true;}
unsigned neo_engine_render(NeoEngine*e,short*out,unsigned frames){if(!e||!out||e->problem||e->ended)return 0;unsigned done=0;int l[256],r[256];while(done<frames){if(!events(e)||e->ended)break;unsigned n=frames-done;if(n>256)n=256;if(n>e->remain)n=e->remain;core_render(e,n,l,r);for(unsigned i=0;i<n;i++){out[2*(done+i)]=l[i]<-32768?-32768:l[i]>32767?32767:l[i];out[2*(done+i)+1]=r[i]<-32768?-32768:r[i]>32767?32767:r[i];}done+=n;e->remain-=n;}return done;}
const char*neo_engine_title(const NeoEngine*e){return e?e->title:"";}const char*neo_engine_author(const NeoEngine*e){return e?e->author:"";}const char*neo_engine_format(const NeoEngine*){return "Neo Geo YM2610 / FM + SSG + ADPCM-A/B";}unsigned neo_engine_subsongs(const NeoEngine*){return 1;}unsigned neo_engine_refresh(const NeoEngine*){return 0;}


const char* neo_engine_game(const NeoEngine*e){return e?e->game:"";}
void neo_engine_activity(const NeoEngine*e,unsigned*a,unsigned*b){if(!e){if(a)*a=0;if(b)*b=0;return;}if(e->c060)neo060_activity((const Neo060*)e->chip,a,b);else neo_core_activity(e?e->chip:0,a,b);}
