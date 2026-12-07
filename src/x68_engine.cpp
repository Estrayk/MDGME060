/* Bounded YM2151 + MSM6258 VGM adapter. MIT. */
#include "x68_engine.h"
#include "x68_cores.h"
#include "x68c.h"
#include <zlib.h>
#include <vector>
#include <string>
#include <string.h>
#include <new>
#include <stdint.h>
#ifdef MD_X68_FIXED_CORE
#define X68_CORE_FIELD static const bool c060 = MD_X68_FIXED_CORE
#define X68_CORE_INIT
#define X68_CORE_ASSIGN(e,v) ((void)0)
#define X68_CORE_ACCEPT(v) ((v) == bool(MD_X68_FIXED_CORE))
#else
#define X68_CORE_FIELD bool c060
#define X68_CORE_INIT ,c060(false)
#define X68_CORE_ASSIGN(e,v) ((e)->c060=(v))
#define X68_CORE_ACCEPT(v) true
#endif
static unsigned u32(const unsigned char* p){return (unsigned)p[0]|((unsigned)p[1]<<8)|((unsigned)p[2]<<16)|((unsigned)p[3]<<24);}
static unsigned u16(const unsigned char* p){return p[0]|((unsigned)p[1]<<8);}
struct Block {unsigned start,size;Block(unsigned s,unsigned n):start(s),size(n){}};
struct Stream {
    unsigned id,hz,phase,start,count,index,step,base;
    bool setup,data,active,repeat,reverse;
    Stream():id(0),hz(0),phase(0),start(0),count(0),index(0),step(1),base(0),setup(false),data(false),active(false),repeat(false),reverse(false){}
};
struct X68Engine {
    std::vector<unsigned char> bytes,bank;
    std::vector<Block> blocks;
    void *ym,*oki;unsigned rate,start,end,pos,loop,remaining,remainder,oki_phase,oki_hz;
    int pcm_l,pcm_r;bool ended,repeat;X68_CORE_FIELD;
    Stream stream;const char* problem;
    std::string title,author,game;
    X68Engine():ym(0),oki(0),rate(0),start(0),end(0),pos(0),loop(0),remaining(0),remainder(0),oki_phase(0),oki_hz(0),pcm_l(0),pcm_r(0),ended(false),repeat(false) X68_CORE_INIT ,problem(0){}
    ~X68Engine(){if(c060){x68c_ym_close((X68cYM*)ym);x68c_pcm_close((X68cPCM*)oki);}else{x68_ym_close(ym);x68_oki_close(oki);}}
};
// Core dispatch: "jarek" (libvgm cores) or "claude060" (src/x68c_*.c).
static void ym_write(X68Engine* e,unsigned r,unsigned v){if(e->c060)x68c_ym_write((X68cYM*)e->ym,r,v);else x68_ym_write(e->ym,r,v);}
static void oki_write(X68Engine* e,unsigned r,unsigned v){if(e->c060)x68c_pcm_write((X68cPCM*)e->oki,r,v);else x68_oki_write(e->oki,r,v);}
static unsigned oki_rate(X68Engine* e){return e->c060?x68c_pcm_rate((X68cPCM*)e->oki):x68_oki_rate(e->oki);}
static std::string tag(const std::vector<unsigned char>& b,unsigned& p,unsigned end){std::string s;while(p+1<end){unsigned c=u16(&b[p]);p+=2;if(!c)break;if(s.size()<255)s+=(c<128?(char)c:'?');}return s;}
static const char* load(X68Engine* e,const char* path){
    gzFile f=gzopen(path,"rb");if(!f)return "Cannot open VGM/VGZ";
    unsigned char block[512];int got;const unsigned cap=32*1024*1024;
    while((got=gzread(f,block,sizeof block))>0){if(e->bytes.size()>cap-(unsigned)got){gzclose(f);return "VGM exceeds 32 MiB decompressed limit";}e->bytes.insert(e->bytes.end(),block,block+got);}
    int closed=gzclose(f);if(got<0||closed!=Z_OK)return "Damaged VGM/VGZ stream";
    const std::vector<unsigned char>& b=e->bytes;unsigned size=b.size();if(size<64||memcmp(&b[0],"Vgm ",4))return "Invalid VGM header";
    unsigned ver=u32(&b[8]),offset=ver>=0x150?u32(&b[0x34]):0;
    if(offset && offset>size-0x34)return "Invalid VGM data offset";
    e->start=offset?offset+0x34:64;if(e->start<64||e->start>=size)return "Invalid VGM header length";
    unsigned eof=u32(&b[4]);if(eof>size-4 || (eof && eof+4<=e->start))return "Invalid VGM EOF offset";e->end=eof?eof+4:size;
    unsigned clock=u32(&b[0x30]);if(!clock||(clock&0xc0000000U)||clock>20000000)return "One YM2151 is required; alternate/dual mode unsupported";
    unsigned oki=0,flags=0;if(ver>=0x161 && e->start>=0x98){oki=u32(&b[0x90]);flags=b[0x94];}
    if(oki && ((oki&0xc0000000U)||oki>20000000))return "Invalid/dual MSM6258 clock";
    if(ver>=0x170 && e->start>=0xc0 && u32(&b[0xbc]))return "VGM extra-header volume/clock overrides are not supported yet";
    if(oki && !(flags&4))return "MSM6258 3-bit ADPCM is not supported by this core";
    const unsigned other[]={0x0c,0x10,0x2c,0x38,0x40,0x44,0x48,0x4c,0x50,0x54,0x58,0x5c,0x60,0x64,0x68,0x6c,0x70,0x74,0x80,0x84,0x88,0x8c,0x98,0x9c,0xa0,0xa4,0xa8,0xac,0xb0,0xb4,0xb8,0xc0,0xc4,0xc8,0xd0,0xd4,0xd8,0xdc,0xe0};
    for(unsigned i=0;i<sizeof other/sizeof *other;++i)if(other[i]+4<=e->start && u32(&b[other[i]]))return "X68000 profile supports YM2151 and MSM6258 only";
    unsigned loop=u32(&b[0x1c]);if(loop && (loop>e->end-0x1c||loop+0x1c<e->start||loop+0x1c>=e->end))return "Invalid VGM loop offset";e->loop=loop?loop+0x1c:0;
    bool loop_ok=!loop,ended=false,wait=false;
    for(unsigned p=e->start;p<e->end;){if(p==e->loop)loop_ok=true;unsigned op=b[p++],n=0;
        if(op==0x54 || op==0xb7 || op==0x61)n=2;
        else if(op==0x90||op==0x91||op==0x95)n=4;
        else if(op==0x92)n=5;else if(op==0x93)n=10;else if(op==0x94)n=1;
        else if(op==0x62||op==0x63||(op>=0x70&&op<=0x7f))wait=true;
        else if(op==0x66){ended=true;break;}
        else if(op==0x67){if(e->end-p<6||b[p]!=0x66||b[p+1]!=4)return "Only uncompressed MSM6258 sample banks are supported";unsigned len=u32(&b[p+2]);p+=6;
            if(len>e->end-p || e->blocks.size()>=65536)return "Invalid MSM6258 data block";
            e->blocks.push_back(Block(e->bank.size(),len));e->bank.insert(e->bank.end(),b.begin()+p,b.begin()+p+len);p+=len;continue;
        }else return "Unsupported X68000 VGM command";
        if(n>e->end-p)return "Truncated VGM command";
        if(op==0x61 && u16(&b[p]))wait=true;
        if((op==0xb7||op>=0x90&&op<=0x95) && !oki)return "VGM uses MSM6258 commands without its clock";
        if(op==0xb7 && !(b[p]<=2 || b[p]>=8&&b[p]<=12))return "Unsupported MSM6258 register/second chip";
        p+=n;
    }
    if(!ended||!wait||!loop_ok)return "VGM lacks end/wait or has invalid loop entry";
    unsigned gd=u32(&b[0x14]);if(gd && gd<=e->end-0x14 && gd+0x14<=e->end-12){unsigned p=gd+0x14;if(!memcmp(&b[p],"Gd3 ",4)){unsigned len=u32(&b[p+8]);p+=12;if(len<=e->end-p){unsigned end=p+len;e->title=tag(b,p,end);tag(b,p,end);e->game=tag(b,p,end);for(int i=0;i<3;++i)tag(b,p,end);e->author=tag(b,p,end);}}}
    if(e->c060){
        e->ym=x68c_ym_create(clock,e->rate);if(!e->ym)return "Cannot allocate YM2151";
        if(!x68c_ym_tables_ok())return "YM2151 compact table self-check failed";
        if(oki){e->oki=x68c_pcm_create(oki,flags);if(!e->oki)return "Cannot allocate MSM6258";e->oki_hz=oki_rate(e);}
    }else{
    e->ym=x68_ym_create(clock,e->rate);if(!e->ym)return "Cannot allocate YM2151";
    if(!x68_ym_tables_ok())return "YM2151 compact table self-check failed";
    if(oki){e->oki=x68_oki_create(oki,flags);if(!e->oki)return "Cannot allocate MSM6258";e->oki_hz=x68_oki_rate(e->oki);}
    }
    return 0;
}
int x68_engine_restart(X68Engine* e){if(!e)return 0;if(e->c060)x68c_ym_reset((X68cYM*)e->ym);else x68_ym_reset(e->ym);if(e->oki){if(e->c060)x68c_pcm_reset((X68cPCM*)e->oki);else x68_oki_reset(e->oki);e->oki_hz=oki_rate(e);}e->pos=e->start;e->remaining=e->remainder=e->oki_phase=0;e->pcm_l=e->pcm_r=0;e->stream=Stream();e->ended=false;e->problem=0;return 1;}
X68Engine* x68_engine_open(const char* path,unsigned rate,const char* core,unsigned subsong,const char** err){
    const char* error=0;X68Engine* e=0;
    bool c060=core&&!strcmp(core,"claude060");
    if(!path||!core||((strcmp(core,"jarek")&&!c060)||!X68_CORE_ACCEPT(c060))||subsong||rate<8000||rate>48000)error="Invalid X68000 engine parameters";
    if(!error){e=new(std::nothrow) X68Engine;if(!e)error="Out of memory";else {e->rate=rate;X68_CORE_ASSIGN(e,c060);error=load(e,path);}}
    if(error){delete e;e=0;}else x68_engine_restart(e);if(err)*err=error;return e;
}
void x68_engine_close(X68Engine* e){delete e;}
const char* x68_engine_error(const X68Engine* e){return e?e->problem:0;}
void x68_engine_loop(X68Engine* e,int loop){if(e)e->repeat=loop!=0;}
static void send_byte(X68Engine* e){Stream& s=e->stream;if(!s.active)return;
    unsigned index=s.reverse?s.count-1-s.index:s.index;
    oki_write(e,1,e->bank[s.start+index*s.step]);
    if(++s.index==s.count){if(s.repeat)s.index=0;else s.active=false;}
}
static const char* start_stream(X68Engine* e,unsigned start,unsigned count,bool repeat,bool reverse){Stream& s=e->stream;
    if(!s.setup||!s.data||!s.hz)return "Incomplete MSM6258 stream setup";
    if(start>e->bank.size()||s.base>e->bank.size()-start)return "MSM6258 stream offset outside bank";start+=s.base;
    if(!count || start>=e->bank.size() || (uint64_t)(count-1)*s.step>=e->bank.size()-start)return "MSM6258 stream length outside bank";
    s.start=start;s.count=count;s.index=s.phase=0;s.repeat=repeat;s.reverse=reverse;s.active=true;send_byte(e);return 0;
}
static const char* commands(X68Engine* e){unsigned budget=65536;const unsigned char* b=&e->bytes[0];
    while(!e->remaining && !e->ended){if(!budget--)return "Too many X68000 events without audio";
        unsigned op=b[e->pos++],p=e->pos,ticks=0;Stream& s=e->stream;
        if(op==0x54){ym_write(e,b[p],b[p+1]);e->pos+=2;}
        else if(op==0xb7){oki_write(e,b[p],b[p+1]);
            if(b[p]==0 && ((b[p+1]&1)||!(b[p+1]&2)))e->pcm_l=e->pcm_r=0;
            if(b[p]==2){if(b[p+1]&2)e->pcm_l=0;if(b[p+1]&1)e->pcm_r=0;}e->oki_hz=oki_rate(e);if(!e->oki_hz||e->oki_hz>192000)return "Invalid MSM6258 sample clock";e->pos+=2;}
        else if(op==0x67)e->pos+=6+u32(b+p+2);
        else if(op==0x61){ticks=u16(b+p);e->pos+=2;}
        else if(op==0x62)ticks=735;else if(op==0x63)ticks=882;else if(op>=0x70&&op<=0x7f)ticks=(op&15)+1;
        else if(op==0x66){if(e->repeat){if(e->loop)e->pos=e->loop;else x68_engine_restart(e);}else e->ended=true;}
        else {
            if(op==0x90){if(b[p+1]!=0x17||b[p+2]||b[p+3]!=1)return "Only MSM6258 data-port streams are supported";if(s.setup && s.id!=b[p])return "Multiple MSM6258 streams are not supported";s.id=b[p];s.setup=true;e->pos+=4;}
            else {if(op==0x94 && b[p]==255){s.active=false;++e->pos;continue;}
                if(!s.setup||b[p]!=s.id)return "Unknown MSM6258 stream ID";
                if(op==0x91){if(b[p+1]!=4||!b[p+2])return "Invalid MSM6258 sample bank/step";s.step=b[p+2];s.base=b[p+3];if(s.base>=s.step)return "MSM6258 stream base must be smaller than step";s.data=true;e->pos+=4;}
                else if(op==0x92){s.hz=u32(b+p+1);if(!s.hz||s.hz>192000)return "Unsupported MSM6258 stream frequency";e->pos+=5;}
                else if(op==0x94){s.active=false;++e->pos;}
                else if(op==0x95){unsigned id=u16(b+p+1),flags=b[p+3];if(id>=e->blocks.size()||(flags&~0x11))return "Invalid MSM6258 block ID/flags";const Block& bl=e->blocks[id];const char* err=start_stream(e,bl.start,bl.size/s.step,flags&1,flags&0x10);if(err)return err;e->pos+=4;}
                else if(op==0x93){unsigned start=u32(b+p+1),mode=b[p+5],count=u32(b+p+6);if((mode&15)!=1 || (mode&~0x91))return "MSM6258 command 93 requires command-count mode";const char* err=start_stream(e,start,count,mode&0x80,mode&0x10);if(err)return err;e->pos+=10;}
                else return "Invalid X68000 stream command";
            }
        }
        if(ticks){
            if(e->rate==44100){e->remaining=ticks;e->remainder=0;}
            else if(e->rate==22050){unsigned n=(ticks&1)+(e->remainder!=0);e->remaining=(ticks>>1)+(n>>1);e->remainder=(n&1)?22050:0;}
            else {unsigned n=ticks*e->rate+e->remainder;e->remaining=n/44100;e->remainder=n%44100;}
        }
    }return 0;
}
static short clip(int n){return n>32767?32767:n< -32768?-32768:(short)n;}
unsigned x68_engine_render(X68Engine* e,short* out,unsigned frames){if(!e||!out||e->ended||e->problem)return 0;
    unsigned done=0;int left[256],right[256];
    while(done<frames){e->problem=commands(e);if(e->problem||e->ended)break;
        unsigned n=frames-done;if(n>e->remaining)n=e->remaining;if(n>256)n=256;
        if(e->c060){
            // Same per-sample order as the loop below, in src/x68c_pcm.c.
            x68c_ym_render((X68cYM*)e->ym,n,left,right);
            if(e->oki){Stream& s=e->stream;X68cStream cs;
                cs.hz=s.hz;cs.phase=s.phase;cs.start=s.start;cs.count=s.count;cs.index=s.index;cs.step=s.step;
                cs.active=s.active;cs.repeat=s.repeat;cs.reverse=s.reverse;
                x68c_pcm_mix((X68cPCM*)e->oki,&cs,e->bank.empty()?0:&e->bank[0],e->rate,&e->oki_phase,e->oki_hz,&e->pcm_l,&e->pcm_r,left,right,out+done*2,n);
                s.phase=cs.phase;s.index=cs.index;s.active=cs.active!=0;
            }else x68c_clip(left,right,out+done*2,n);
            done+=n;e->remaining-=n;continue;
        }
        x68_ym_render(e->ym,n,left,right);
        if(e->oki){Stream& s=e->stream;for(unsigned i=0;i<n;++i){
            // Advance output-time accumulators; stream bytes precede decoder ticks.
            if(s.active){s.phase+=s.hz;while(s.active && s.phase>=e->rate){s.phase-=e->rate;send_byte(e);}}
            e->oki_phase+=e->oki_hz;while(e->oki_phase>=e->rate){e->oki_phase-=e->rate;x68_oki_sample(e->oki,&e->pcm_l,&e->pcm_r);}
            // libvgm default relative levels: YM2151 0x100, MSM6258 0x1c0.
            // Keep fixed headroom before the final signed 16-bit clamp.
            left[i]=(left[i]*4+e->pcm_l*7)/8;
            right[i]=(right[i]*4+e->pcm_r*7)/8;
        }}
        for(unsigned i=0;i<n;++i){out[(done+i)*2]=clip(left[i]);out[(done+i)*2+1]=clip(right[i]);}
        done+=n;e->remaining-=n;
    }return done;
}
void x68_engine_activity(const X68Engine* e,unsigned* fm,unsigned* pcm){if(fm)*fm=e?(e->c060?x68c_ym_activity((const X68cYM*)e->ym):x68_ym_activity(e->ym)):0;if(pcm)*pcm=e&&(e->pcm_l||e->pcm_r)?1:0;}
const char* x68_engine_title(const X68Engine* e){return e?e->title.c_str():"";}
const char* x68_engine_author(const X68Engine* e){return e?e->author.c_str():"";}
const char* x68_engine_game(const X68Engine* e){return e?e->game.c_str():"";}
const char* x68_engine_format(const X68Engine* e){return e&&e->oki?"VGM/VGZ (YM2151 + MSM6258)":"VGM/VGZ (YM2151)";}
unsigned x68_engine_subsongs(const X68Engine*){return 1;}
unsigned x68_engine_refresh(const X68Engine*){return 0;}
