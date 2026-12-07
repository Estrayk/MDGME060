#ifndef MD_ENGINE_H
#define MD_ENGINE_H
#include "Vgm_Emu.h"
const char *validate_vgm(const unsigned char *, long size);
const char *normalize_vgm(unsigned char *,long size,unsigned *padding = 0);
const char *load_vgm(Vgm_Emu &, const char *path, bool report_notes = true);
#endif
