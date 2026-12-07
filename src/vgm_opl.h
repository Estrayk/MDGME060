/* Exact, bounded single-YM3812 VGM adapter. SPDX-License-Identifier: MIT */
#ifndef VGM_OPL_H
#define VGM_OPL_H
#include "player.h"
#include <vector>
class OplVgm : public CPlayer {
    std::vector<unsigned char> bytes;
    unsigned start,end,pos,delay,chip_clock;
    const char* problem;
    std::string title,author,game;
public:
    OplVgm(Copl* c):CPlayer(c),start(0),end(0),pos(0),delay(0),chip_clock(0),problem(0){}
    bool load(const std::string&,const CFileProvider&);
    bool update();
    void rewind(int){pos=start;delay=0;opl->init();}
    float getrefresh(){return delay?44100.0f/delay:44100.0f;}
    std::string gettype(){return "VGM/VGZ (single YM3812)";}
    std::string gettitle(){return title;}
    std::string getauthor(){return author;}
    const std::string& getgame() const{return game;}
    unsigned delay_ticks() const{return delay;}
    unsigned clock() const{return chip_clock;}
    const char* error() const{return problem;}
};
#endif
