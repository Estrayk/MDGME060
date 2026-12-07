#define OPT_ALIGNTAB
#define OPT_TLSHIFT2
#define OPT_EG
/* Glue: MIT. Included core retains GPL-2.0-or-later license. */
#include "x68_cores.h"
#include "../vendor/libvgm/emu/cores/ym2151_fable.c"
void* x68_ym_create(unsigned clock,unsigned rate){void* p=ym2151_init(clock,rate);if(p)ym2151_reset_chip(p);return p;}
void x68_ym_close(void* p){if(p)ym2151_shutdown(p);}
void x68_ym_reset(void* p){ym2151_reset_chip(p);}
void x68_ym_write(void* p,unsigned reg,unsigned data){ym2151_write_reg(p,reg,data);}
void x68_ym_render(void* p,unsigned n,int* l,int* r){DEV_SMPL* b[]={l,r};ym2151_update_one(p,n,b);}
unsigned x68_ym_activity(const void* p){
    const YM2151* c=(const YM2151*)p;unsigned result=0;
    static const unsigned carriers[]={8,8,8,8,12,14,14,15};
    for(unsigned ch=0;ch<8;++ch){if(!c->pan[ch*2] && !c->pan[ch*2+1])continue;
        unsigned mask=carriers[c->connect[ch]&7];
        for(unsigned op=0;op<4;++op){const YM2151Operator* o=&c->oper[ch*4+op];
            if((mask&(1U<<op)) && o->state && o->volume+(int)o->tl<ENV_QUIET){result|=1U<<ch;break;}
        }
    }return result;
}

/* Check the compact identities against tables built by this platform's math
 * libraries. Run before benchmarking, once per file load. */
int x68_ym_tables_ok(void){
#ifdef OPT_TLSHIFT2
    unsigned i;for(i=0;i<SIN_LEN;i++)if(sin_tab[i]!=(unsigned)(sin_mag[i&(SIN_LEN/2-1)]*2+(i>=SIN_LEN/2)))return 0;
    for(i=0;i<TL_TAB_LEN;i++){int v=(unsigned)tl_base[(i>>1)&(TL_RES_LEN-1)]>>(i>>9);if(i&1)v=-v;if(v!=tl_tab[i])return 0;}
    for(i=0;i<TL_RES_LEN;i++)if(tl_base[i]>=8192)return 0;
#endif
#ifdef OPT_ALIGNTAB
    if(((uintptr_t)tl_tab&15)||((uintptr_t)sin_tab&15))return 0;
#endif
    return 1;
}
