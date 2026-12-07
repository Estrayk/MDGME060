/* X68000 VGM engine. SPDX-License-Identifier: MIT */
#ifndef X68_ENGINE_H
#define X68_ENGINE_H
#ifdef __cplusplus
extern "C" {
#endif
struct X68Engine;
struct X68Engine* x68_engine_open(const char*,unsigned,const char*,unsigned,const char**);
void x68_engine_close(struct X68Engine*);
const char* x68_engine_error(const struct X68Engine*);
unsigned x68_engine_render(struct X68Engine*,short*,unsigned);
int x68_engine_restart(struct X68Engine*);
void x68_engine_loop(struct X68Engine*,int);
void x68_engine_activity(const struct X68Engine*,unsigned*,unsigned*);
const char* x68_engine_title(const struct X68Engine*);
const char* x68_engine_author(const struct X68Engine*);
const char* x68_engine_game(const struct X68Engine*);
const char* x68_engine_format(const struct X68Engine*);
unsigned x68_engine_subsongs(const struct X68Engine*);
unsigned x68_engine_refresh(const struct X68Engine*);
#ifdef __cplusplus
}
#endif
#endif
