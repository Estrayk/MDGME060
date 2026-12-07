#ifndef MD_TRACK_SCREEN_H
#define MD_TRACK_SCREEN_H
#include "Vgm_Emu.h"
void print_track_screen(Vgm_Emu &, const char *path, long rate, long bits,
    long frames, long seconds, bool fast, bool benchmark);
#endif
