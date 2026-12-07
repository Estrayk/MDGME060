/* Original glue to unmodified libvgm cores. MIT. */
#ifndef X68_CORES_H
#define X68_CORES_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
void* x68_ym_create(unsigned clock,unsigned rate);
void x68_ym_close(void*);
void x68_ym_reset(void*);
void x68_ym_write(void*,unsigned reg,unsigned data);
void x68_ym_render(void*,unsigned n,int* left,int* right);
unsigned x68_ym_activity(const void*);
int x68_ym_tables_ok(void);
void* x68_oki_create(unsigned clock,unsigned flags);
void x68_oki_close(void*);
void x68_oki_reset(void*);
void x68_oki_write(void*,unsigned reg,unsigned data);
unsigned x68_oki_rate(void*);
void x68_oki_sample(void*,int* left,int* right);
#ifdef __cplusplus
}
#endif
#endif
