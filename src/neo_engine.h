#ifndef NEO_ENGINE_H
#define NEO_ENGINE_H
#ifdef __cplusplus
extern "C" {
#endif
struct NeoEngine;
struct NeoEngine* neo_engine_open(const char*,unsigned,const char*,unsigned,const char**);
void neo_engine_close(struct NeoEngine*);
const char* neo_engine_error(const struct NeoEngine*);
unsigned neo_engine_render(struct NeoEngine*,short*,unsigned);
int neo_engine_restart(struct NeoEngine*);
void neo_engine_loop(struct NeoEngine*,int);
const char* neo_engine_title(const struct NeoEngine*);
void neo_engine_activity(const struct NeoEngine*,unsigned*,unsigned*);
const char* neo_engine_game(const struct NeoEngine*);
const char* neo_engine_author(const struct NeoEngine*);
const char* neo_engine_format(const struct NeoEngine*);
unsigned neo_engine_subsongs(const struct NeoEngine*);
unsigned neo_engine_refresh(const struct NeoEngine*);
#ifdef __cplusplus
}
#endif
#endif
