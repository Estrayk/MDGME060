#ifndef NEO_CORE_H
#define NEO_CORE_H
#ifdef __cplusplus
extern "C" {
#endif
void* neo_core_open(unsigned,unsigned,unsigned,unsigned);
void neo_core_close(void*);
void neo_core_reset(void*);
void neo_core_activity(const void*,unsigned*,unsigned*);
void neo_core_gain(void*,unsigned,unsigned,unsigned);
void neo_core_write(void*,unsigned,unsigned,unsigned);
void neo_core_rom(void*,unsigned,unsigned,unsigned,const unsigned char*);
void neo_core_render(void*,unsigned,int*,int*);
#ifdef __cplusplus
}
#endif
#endif
