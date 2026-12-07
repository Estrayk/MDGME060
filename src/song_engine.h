/* Unified playback facade. SPDX-License-Identifier: MIT */
#ifndef SONG_ENGINE_H
#define SONG_ENGINE_H
#include "engine.h"
#include "opl_engine.h"
#include "x68_engine.h"
#include "neo_engine.h"
class SongEngine {
    Vgm_Emu* md; OplEngine* opl; X68Engine* x68; NeoEngine* neo;
    const char* play_internal(unsigned,short*,bool);
    SongEngine(const SongEngine&); SongEngine& operator=(const SongEngine&);
public:
    SongEngine():md(0),opl(0),x68(0),neo(0){}
    ~SongEngine(){delete md;opl_engine_close(opl);x68_engine_close(x68);neo_engine_close(neo);}
    const char* open(const char*,long,bool);
    bool is_neo() const {return neo!=0;}
    bool is_x68() const {return x68!=0;}
    bool is_opl() const {return opl!=0;}
    bool shows_format() const {return opl && !opl_engine_is_vgm(opl);}
    void info(track_info_t&);
    const char* play(unsigned,short*);
    const char* play_fragment(unsigned n,short*p,bool first){return play_internal(n,p,first);}
    void activity(unsigned&,unsigned&,bool&,int&);
};
#endif
