/* Reusable D00/OPL engine. SPDX-License-Identifier: MIT */
#ifndef OPL_ENGINE_H
#define OPL_ENGINE_H
#ifdef __cplusplus
extern "C" {
#endif
struct OplEngine;
/* Only one active FMOPL instance: upstream core uses shared synthesis state. */
struct OplEngine* opl_engine_open(const char* path, unsigned rate,
                                const char* core, unsigned subsong,
                                const char** error);
void opl_engine_activity(const struct OplEngine*, unsigned* melodic, unsigned* drums, int* rhythm);
void opl_engine_close(struct OplEngine*);
const char* opl_engine_error(const struct OplEngine*);
/* Returns frames generated, possibly short at natural song/loop end. */
unsigned opl_engine_render(struct OplEngine*, short* stereo, unsigned frames);
int opl_engine_restart(struct OplEngine*);
const char* opl_engine_title(const struct OplEngine*);
const char* opl_engine_author(const struct OplEngine*);
const char* opl_engine_format(const struct OplEngine*);
const char* opl_engine_game(const struct OplEngine*);
int opl_engine_is_vgm(const struct OplEngine*);
unsigned opl_engine_subsongs(const struct OplEngine*);
unsigned opl_engine_refresh(const struct OplEngine*);
#ifdef __cplusplus
}
#endif
#endif
