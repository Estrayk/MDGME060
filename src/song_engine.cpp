/* Unified playback facade. SPDX-License-Identifier: MIT */
#include "song_engine.h"
#include "zlib.h"
#include <string.h>
#include <stdio.h>
#include <new>
// Selected X68000 core; build.ps1 -X68Core jarek permits reference builds.
#ifndef X68_GUI_CLAUDE060
#define X68_GUI_CLAUDE060 1
#endif
#if X68_GUI_CLAUDE060
#define X68_GUI_CORE "claude060"
#else
#define X68_GUI_CORE "jarek"
#endif
#ifndef NEO_GUI_CLAUDE060
#define NEO_GUI_CLAUDE060 1
#endif
#if NEO_GUI_CLAUDE060
#define NEO_GUI_CORE "claude060"
#else
#define NEO_GUI_CORE "mame"
#endif
// OPL2 core used by the GUI; build.ps1 -OplCore selects it (default claude060).
#ifndef OPL_GUI_CLAUDE060
#define OPL_GUI_CLAUDE060 1
#endif
#if OPL_GUI_CLAUDE060
#define OPL_GUI_CORE "claude060"
#else
#define OPL_GUI_CORE "fmopl"
#endif
static unsigned long le32(const unsigned char* p){return (unsigned long)p[0]|((unsigned long)p[1]<<8)|((unsigned long)p[2]<<16)|((unsigned long)p[3]<<24);}
const char* SongEngine::open(const char* path,long rate,bool fast)
{
    delete md;md=0;opl_engine_close(opl);opl=0;x68_engine_close(x68);x68=0;neo_engine_close(neo);neo=0;
    const char* dot=strrchr(path,'.');char ext[8]={0};
    if(dot){unsigned i=0;for(;dot[i] && i<7;++i)ext[i]=dot[i]>='A'&&dot[i]<='Z'?dot[i]+32:dot[i];}
    bool use_opl=!strcmp(ext,".d00")||!strcmp(ext,".rad")||!strcmp(ext,".hsc");
    if(!use_opl && strcmp(ext,".vgm") && strcmp(ext,".vgz"))return "Supported formats: D00, RAD, HSC, VGM/VGZ";
    if(!use_opl){
        unsigned char h[128]={0};gzFile f=gzopen(path,"rb");if(!f)return "Cannot open music file";
        int n=gzread(f,h,sizeof h);gzclose(f);
        if(n<64 || memcmp(h,"Vgm ",4))return "Invalid VGM header";
        unsigned long ver=le32(h+8),off=ver>=0x150?le32(h+0x34):0;
        unsigned long start=off?off+0x34:0x40;
        if(ver>=0x151 && start>=0x50 && n>=0x50 && le32(h+0x4c)){
const char*err=0;neo=neo_engine_open(path,(unsigned)rate,NEO_GUI_CORE,0,&err);
if(neo)neo_engine_loop(neo,1);return err?err:(neo?0:"Cannot create Neo Geo engine");
}
        if(le32(h+0x30)){
            const char* err=0;x68=x68_engine_open(path,(unsigned)rate,X68_GUI_CORE,0,&err);
            if(x68)x68_engine_loop(x68,1);return err?err:(x68?0:"Cannot create X68000 engine");
        }
        if(ver>=0x151 && start>=0x54 && n>=0x54 && le32(h+0x50))use_opl=true;
    }
    if(use_opl){const char* err=0;opl=opl_engine_open(path,(unsigned)rate,OPL_GUI_CORE,0,&err);return err?err:(opl?0:"Cannot create OPL engine");}
    md=new(std::nothrow) Vgm_Emu;if(!md)return "Not enough memory";
    md->performance_mode(fast,0);md->ignore_silence(true);
    const char* err=md->set_sample_rate(rate);if(!err)err=load_vgm(*md,path,false);if(!err)err=md->start_track(0);return err;
}
void SongEngine::info(track_info_t& i){
    memset(&i,0,sizeof i);if(md)md->track_info(&i,0);
    else if(neo){snprintf(i.song,sizeof i.song,"%s",neo_engine_title(neo));snprintf(i.author,sizeof i.author,"%s",neo_engine_author(neo));snprintf(i.game,sizeof i.game,"%s",neo_engine_game(neo));}
    else if(x68){snprintf(i.song,sizeof i.song,"%s",x68_engine_title(x68));snprintf(i.author,sizeof i.author,"%s",x68_engine_author(x68));snprintf(i.game,sizeof i.game,"%s",x68_engine_game(x68));}
    else if(opl){snprintf(i.song,sizeof i.song,"%s",opl_engine_title(opl));snprintf(i.author,sizeof i.author,"%s",opl_engine_author(opl));if(opl_engine_is_vgm(opl))snprintf(i.game,sizeof i.game,"%s",opl_engine_game(opl));else snprintf(i.game,sizeof i.game,"YM3812-OPL2 | %s",opl_engine_format(opl));}
}
const char* SongEngine::play(unsigned frames,short* out){return play_internal(frames,out,true);}
const char* SongEngine::play_internal(unsigned frames,short* out,bool first){
    if(md){const char* err=0;if(first && md->track_ended()){err=md->start_track(0);if(err)return err;if(md->track_ended())return "Empty song";}
        err=first?md->play(frames*2,out):md->play_continuation(frames*2,out);return err?err:md->warning();}
    if(neo){unsigned got=neo_engine_render(neo,out,frames);const char*err=neo_engine_error(neo);return err?err:got==frames?0:"Neo Geo playback ended";}
    if(x68){unsigned got=x68_engine_render(x68,out,frames);const char* err=x68_engine_error(x68);return err?err:got==frames?0:"X68000 playback ended";}
    if(!opl)return "No song loaded";
    unsigned done=0;bool empty=false;
    while(done<frames){unsigned n=opl_engine_render(opl,out+done*2,frames-done);done+=n;
        const char* err=opl_engine_error(opl);if(err)return err;if(done==frames)break;
        if(!n && empty)return "Empty OPL song";empty=!n;
        if(!opl_engine_restart(opl))return "Cannot restart OPL song";
    }return 0;
}
void SongEngine::activity(unsigned& first,unsigned& second,bool& dac,int& mode){
    if(md){mode=0;md->channel_activity(first,second,dac);return;}
    if(neo){neo_engine_activity(neo,&first,&second);dac=false;mode=4;return;}
    if(x68){unsigned fm=0,pcm=0;x68_engine_activity(x68,&fm,&pcm);first=fm&255;second=pcm&1;dac=false;mode=3;return;}
    unsigned voices=0,drums=0;int rhythm=0;opl_engine_activity(opl,&voices,&drums,&rhythm);dac=false;
    mode=rhythm?2:1;first=voices&(rhythm?63:31);second=rhythm?drums:(voices>>5)&15;
}
