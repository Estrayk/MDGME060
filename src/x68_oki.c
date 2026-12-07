/* Glue: MIT. Included core retains BSD-3-Clause license. */
#include "x68_cores.h"
#include "../vendor/libvgm/emu/cores/okim6258.c"
void* x68_oki_create(unsigned clock,unsigned flags){MSM6258_CFG cfg={0};DEV_INFO info={0};cfg._genCfg.clock=clock;cfg.divider=flags&3;cfg.adpcmBits=(flags&4)?4:3;cfg.outputBits=(flags&8)?12:10;
    if(device_start_okim6258(&cfg,&info))return NULL;void* p=info.dataPtr->chipInf;device_reset_okim6258(p);return p;}
void x68_oki_close(void* p){if(p)device_stop_okim6258(p);}
void x68_oki_reset(void* p){device_reset_okim6258(p);}
void x68_oki_write(void* p,unsigned r,unsigned v){okim6258_write(p,r,v);}
unsigned x68_oki_rate(void* p){return okim6258_get_vclk(p);}
void x68_oki_sample(void* p,int* l,int* r){DEV_SMPL* b[]={l,r};okim6258_update(p,1,b);}
