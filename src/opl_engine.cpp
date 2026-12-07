/* Reusable multi-format OPL2 engine. SPDX-License-Identifier: MIT */
#include "opl_engine.h"
#include "d00.h"
#include "rad2.h"
#include "hsc.h"
#include "vgm_opl.h"
extern "C" {
#include "fmopl.h"
#include "opl060.h"
}
/* OPL2 core: "fmopl" (vendor/adplug/fmopl.c) or "claude060" (src/opl060.c).
 * The production GUI fixes it at compile time (MD_OPL_FIXED_CORE) so only
 * one core is linked; test CLIs keep both. */
#ifdef MD_OPL_FIXED_CORE
#define OPL_CORE_FIELD static const bool c060 = MD_OPL_FIXED_CORE
#define OPL_CORE_INIT(v)
#define OPL_CORE_ACCEPT(v) ((v) == bool(MD_OPL_FIXED_CORE))
#else
#define OPL_CORE_FIELD bool c060
#define OPL_CORE_INIT(v) ,c060(v)
#define OPL_CORE_ACCEPT(v) true
#endif
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <new>
enum Format {D00,RAD,HSC,VGM,UNKNOWN};
static Format identify(const char* path){
    const char* dot=strrchr(path,'.');if(!dot)return UNKNOWN;
    char ext[8];unsigned n=0;while(dot[n] && n<7){char c=dot[n];ext[n++]=c>='A'&&c<='Z'?c+32:c;}ext[n]=0;
    if(!strcmp(ext,".d00"))return D00;if(!strcmp(ext,".rad"))return RAD;
    if(!strcmp(ext,".hsc"))return HSC;
    if(!strcmp(ext,".vgm")||!strcmp(ext,".vgz"))return VGM;
    return UNKNOWN;
}
class SingleOpl : public Copl {
    FM_OPL* chip;unsigned rate;OPL_CORE_FIELD;
    FM_OPL* create(unsigned hz){return c060?opl060_OPLCreate(OPL_TYPE_YM3812,hz,rate):OPLCreate(OPL_TYPE_YM3812,hz,rate);}
    void destroy(){if(chip){if(c060)opl060_OPLDestroy(chip);else OPLDestroy(chip);}chip=0;}
public:
    SingleOpl(unsigned r,bool use060):chip(0),rate(r) OPL_CORE_INIT(use060){(void)use060;chip=create(3579545);}
    ~SingleOpl(){destroy();}
    bool ready() const{return chip!=0;}
    bool clock(unsigned hz){if(chip && (unsigned)chip->clock==hz)return true;
        destroy();chip=create(hz);return ready();}
    void activity(unsigned* m,unsigned* d,int* r) const {if(c060)opl060_MD_OPLActivity(chip,m,d,r);else MD_OPLActivity(chip,m,d,r);}
    void init(){if(chip){chip->amsCnt=chip->vibCnt=0;if(c060)opl060_OPLResetChip(chip);else OPLResetChip(chip);}currChip=0;}
    void write(int r,int v){if(chip && !currChip){if(c060){opl060_OPLWrite(chip,0,r);opl060_OPLWrite(chip,1,v);}else{OPLWrite(chip,0,r);OPLWrite(chip,1,v);}}}
    void update(short* out,int frames){if(c060)opl060_update(chip,out,frames);else YM3812UpdateOne(chip,out,frames);
        for(int n=frames-1;n>=0;--n)out[n*2]=out[n*2+1]=out[n];}
};
struct OplEngine {
    SingleOpl* chip;CPlayer* player;Format kind;
    unsigned rate,hz,subsong,remaining,remainder,tick_frames,tick_fraction,ticks;
    bool ended;const char* problem;
    std::string title,author,format;
    OplEngine():chip(0),player(0),remaining(0),remainder(0),ended(false),problem(0){}
    ~OplEngine(){delete player;delete chip;}
};
/* Reject incomplete headers before AdPlug's typed header reads. */
static const char* preflight_d00(const char* path) {
    FILE* f=fopen(path,"rb");if(!f)return "Cannot open D00 file";
    unsigned char h[119]={0};
    if(fseek(f,0,SEEK_END)){fclose(f);return "Cannot seek D00 file";}
    long size=ftell(f);rewind(f);
    size_t n=fread(h,1,sizeof h,f);fclose(f);
    if(size<15 || size>16*1024*1024 || n<15)return "Invalid D00 file size";
    bool modern=!memcmp(h,"JCH\x26\x02\x66",6);
    if(modern && n<119)return "Truncated D00 header";
    if(modern && (h[7]&0x80)) {
        f=fopen(path,"rb");if(!f)return "Cannot reopen D00 file";
        if(fseek(f,0x6b,SEEK_SET) || fread(h,1,15,f)!=15){fclose(f);return "Truncated old D00 header";}
        fclose(f);modern=false;
    }
    unsigned hz=modern?h[8]:h[1],version=modern?h[7]:h[0];
    unsigned songs=modern?h[9]:h[2];
    if(!songs || (modern?(version<2 || version>4 || h[6] || h[10]):version>1))
        return "Unsupported D00 header";
    if(!hz && version)return "Invalid D00 tick frequency";
    return 0;
}
static unsigned word(const unsigned char* h){return h[0]|((unsigned)h[1]<<8);}
static const char* preflight(const char* path,Format kind){
    if(kind==UNKNOWN)return "Supported extensions: D00, RAD, HSC, VGM/VGZ";
    if(kind==D00)return preflight_d00(path);
    if(kind==VGM)return 0;
    FILE* f=fopen(path,"rb");if(!f)return "Cannot open music file";
    unsigned char h[128]={0};fseek(f,0,SEEK_END);long length=ftell(f);rewind(f);
    unsigned n=fread(h,1,sizeof h,f);fclose(f);
    if(length<4 || length>16*1024*1024)return "Invalid music file size";
    if(kind==RAD){if(n<18 || memcmp(h,"RAD by REALiTY!!",16))return "Invalid RAD header";
        if(h[16]!=0x10)return "This OPL2 build supports RAD 1.0; RAD 2.x requires OPL3";}
    if(kind==HSC && (length<2739 || length>59188))return "Invalid HSC size";

    return 0;
}
static bool schedule(OplEngine* e,unsigned ticks){
    if(ticks==1){e->remaining=e->tick_frames;e->remainder+=e->tick_fraction;
        if(e->remainder>=e->hz){++e->remaining;e->remainder-=e->hz;}return true;}
    #ifdef OPL_OPT_WAIT
    // rate <= 48000, ticks <= 65535, remainder < hz <= 100000.
    // Keep generic 64-bit fallback for any future larger internal event.
    if(ticks<=65535){uint32_t n=(uint32_t)e->rate*ticks+e->remainder;
        e->remaining=n/e->hz;e->remainder=n%e->hz;return true;}
#endif
    uint64_t n=(uint64_t)e->rate*ticks+e->remainder;
    uint64_t frames=n/e->hz;
    if(frames>0xffffffffU){e->problem="Event delay exceeds output limit";return false;}
    e->remaining=(unsigned)frames;e->remainder=(unsigned)(n%e->hz);return true;
}
OplEngine* opl_engine_open(const char* path,unsigned rate,const char* core,
                             unsigned subsong,const char** error){
    const char* err=0;Format kind=path?identify(path):UNKNOWN;
    bool c060=core && !strcmp(core,"claude060");
    if(!path || !core || rate<8000 || rate>48000)err="Invalid path or sample rate";
    else if(strcmp(core,"fmopl") && !c060)err="OPL2 core must be fmopl or claude060; Nuked is set aside";
    else if(!OPL_CORE_ACCEPT(c060))err="This build contains only the other OPL2 core";
    if(!err)err=preflight(path,kind);
    if(err){if(error)*error=err;return 0;}
    OplEngine* e=new(std::nothrow) OplEngine;
    if(!e){if(error)*error="Out of memory";return 0;}
    e->kind=kind;e->rate=rate;e->subsong=subsong;
    e->chip=new(std::nothrow) SingleOpl(rate,c060);
    if(!e->chip || !e->chip->ready())err="Cannot allocate FMOPL";
    if(!err){switch(kind){
        case D00:e->player=new(std::nothrow) Cd00Player(e->chip);break;
        case RAD:e->player=new(std::nothrow) Crad2Player(e->chip);break;
        case HSC:e->player=new(std::nothrow) ChscPlayer(e->chip);break;
        case VGM:e->player=new(std::nothrow) OplVgm(e->chip);break;
        default:break;
    }if(!e->player)err="Cannot allocate format player";}
    if(!err && !e->player->load(path,CProvider_Filesystem())){
        err=kind==VGM?((OplVgm*)e->player)->error():"AdPlug cannot load this file";
        if(!err)err="Invalid music file";
    }
    if(!err && subsong>=e->player->getsubsongs())err="Subsong number is out of range";
    if(!err){
        e->ticks=1;
        if(kind==HSC){e->hz=91;e->ticks=5;}
        else if(kind==RAD){float hz=e->player->getrefresh();if(hz<19){e->hz=91;e->ticks=5;}else e->hz=(unsigned)hz;}
        else if(kind==VGM){e->hz=44100;if(!e->chip->clock(((OplVgm*)e->player)->clock()))err="Cannot set OPL clock";}
        else e->hz=(unsigned)e->player->getrefresh();
        if(!e->hz || e->hz>100000)err="Invalid format clock";
    }
    if(!err){e->title=e->player->gettitle();e->author=e->player->getauthor();e->format=e->player->gettype();
        e->tick_frames=rate/e->hz;e->tick_fraction=rate%e->hz;opl_engine_restart(e);}
    if(err){delete e;if(error)*error=err;return 0;}if(error)*error=0;return e;
}
void opl_engine_close(OplEngine* e){delete e;}
const char* opl_engine_error(const OplEngine* e){
    if(!e)return 0;if(e->problem)return e->problem;
    return e->kind==D00 && ((Cd00Player*)e->player)->has_data_error()?"Malformed D00 command cycle":0;
}
int opl_engine_restart(OplEngine* e){
    if(!e)return 0;e->chip->init();e->player->rewind(e->subsong);e->remaining=e->remainder=0;e->ended=false;e->problem=0;
    return 1;
}
unsigned opl_engine_render(OplEngine* e,short* out,unsigned frames){
    if(!e || !out || e->ended)return 0;unsigned done=0,budget=65536;
    while(done<frames){
        if(!e->remaining){
            if(!budget--){e->problem="Too many events without output";e->ended=true;break;}
            if(!e->player->update()){e->ended=true;break;}
            unsigned ticks=e->ticks;
            if(e->kind==VGM)ticks=((OplVgm*)e->player)->delay_ticks();
            if(!schedule(e,ticks)){e->ended=true;break;}
            if(!e->remaining)continue;
        }
        unsigned n=frames-done;if(n>e->remaining)n=e->remaining;
        e->chip->update(out+done*2,n);e->remaining-=n;done+=n;
    }return done;
}
const char* opl_engine_title(const OplEngine* e){return e?e->title.c_str():"";}
const char* opl_engine_author(const OplEngine* e){return e?e->author.c_str():"";}
const char* opl_engine_game(const OplEngine* e){return e && e->kind==VGM?((OplVgm*)e->player)->getgame().c_str():"";}
int opl_engine_is_vgm(const OplEngine* e){return e && e->kind==VGM;}
const char* opl_engine_format(const OplEngine* e){return e?e->format.c_str():"";}
unsigned opl_engine_subsongs(const OplEngine* e){return e?e->player->getsubsongs():0;}
unsigned opl_engine_refresh(const OplEngine* e){return e && e->kind!=VGM?e->hz/e->ticks:0;}




void opl_engine_activity(const OplEngine* e,unsigned* m,unsigned* d,int* r){
    if(e)e->chip->activity(m,d,r);else {if(m)*m=0;if(d)*d=0;if(r)*r=0;}
}
