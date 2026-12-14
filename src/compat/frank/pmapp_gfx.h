#ifndef MURM386_PMAPP_GFX_H
#define MURM386_PMAPP_GFX_H
#include "pmapp_abi.h"

/* Internal PicoMite video adapters. Require a frank_gfx_run context. */
int frank_gfx_app_mode(int mode,int depth,pmapp_video *v);
int frank_gfx_app_palette(int start,int count,const uint8_t *rgb);
void frank_gfx_app_wait(void);
void frank_gfx_app_size(int *w,int *h);
#endif
