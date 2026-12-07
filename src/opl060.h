/* MDGME060 - YM3812 (OPL2) core "claude060", see src/opl060.c.
 * Same chip model and API as vendor/adplug/fmopl.c with an opl060_ prefix;
 * opl060_update() replaces YM3812UpdateOne() with identical output.
 * SPDX-License-Identifier: LGPL-2.1-or-later */
#ifndef OPL060_H
#define OPL060_H
#include "fmopl.h"
#ifdef __cplusplus
extern "C" {
#endif
FM_OPL *opl060_OPLCreate(int type, int clock, int rate);
void opl060_OPLDestroy(FM_OPL *OPL);
void opl060_OPLResetChip(FM_OPL *OPL);
int opl060_OPLWrite(FM_OPL *OPL, int a, int v);
unsigned char opl060_OPLRead(FM_OPL *OPL, int a);
int opl060_OPLTimerOver(FM_OPL *OPL, int c);
void opl060_MD_OPLActivity(const FM_OPL *chip, unsigned *melodic, unsigned *drums, int *rhythm);
void opl060_update(FM_OPL *OPL, INT16 *buffer, int length);
/* original generation loop of this copy, for tests */
void opl060_YM3812UpdateOne_ref(FM_OPL *OPL, INT16 *buffer, int length);
#ifdef __cplusplus
}
#endif
#endif
