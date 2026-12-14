/* Frank graphics ABI: frank-dev fk.h / src/api/gfx.c,
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>.
 * Use existing VGA scanout: Mode X and packed-to-planar staging. */
#include <pico.h>
#include "frank_gfx.h"
#if defined(PICO_RP2350) && PICO_RP2350
#include <pico/time.h>
#include <limits.h>
#include <math.h>
#include <string.h>
#include "frank_text.h"
#include "pmapp_gfx.h"
#include "font8x16.h"

extern void *arm_native_app_malloc(size_t n);
extern void arm_native_app_free(void *p);
extern uint32_t arm_elf_yield(void);
extern bool terminate_requested(void);

typedef struct { void *fb; int w,h,bpp,pitch,psram,doubled; } FrankGfxInfo;
#if UINTPTR_MAX == UINT32_MAX
_Static_assert(sizeof(FrankGfxInfo)==28 && offsetof(FrankGfxInfo,doubled)==24,"Frank gfx ABI");
#endif

typedef struct {
    FrankGfxVideo video;
    uint8_t *vram, *backup[2];
    size_t capacity, physical;
    int w,h,bpp,pitch;
#ifndef MURM_EXT_HOST
    uint8_t *packed, *packed_sent;
    uint32_t last_packed_publish;
#endif
    unsigned draw;
    bool doubled, pm_layout;
#ifdef MURM_EXT_HOST
    uint8_t *stage[2], *sent[2];
    uint32_t last_publish;
    bool busy;
#endif
} FrankGfx;
static FrankGfx *active, *visible;
#define GW (active->w)
#define GH (active->h)
#define BPP (active->bpp)
#define PITCH (active->pitch)
#define PLANAR_BYTES(g) ((size_t)(g)->w * (g)->h / 2u)
bool frank_gfx_active(void) { return visible!=NULL; }

static bool wait_frame_limit(uint32_t timeout)
{
#ifdef MURM_EXT_HOST
    /* Observe a complete new SLAVE blanking interval. The scanout latches
     * the requested page during blank; don't reuse the old page too early. */
    if(active && active==visible) {
        FrankGfx *g=active;
        bool was_busy=g->busy;g->busy=true;
        uint32_t start=time_us_32();
        unsigned phase=(frank_bios_gfx_remote_status()&1u)?0u:1u;
        while(phase<3 && !terminate_requested() && (uint32_t)(time_us_32()-start)<=timeout) {
            bool blank=(frank_bios_gfx_remote_status()&1u)!=0;
            if(blank==(phase==1))++phase;
            (void)arm_elf_yield();
        }
        g->busy=was_busy;
        return phase==3 && !terminate_requested();
    }
#endif
    const uint32_t frame=frank_video_frame_count, start=time_us_32();
    while(frank_video_frame_count==frame) {
        if(terminate_requested() || (uint32_t)(time_us_32()-start)>timeout)return false;
        (void)arm_elf_yield();
    }
    return !terminate_requested();
}
static bool wait_frame(void){return wait_frame_limit(100000u);}
static uint8_t *buffer(void)
{
    if(!active || active!=visible)return NULL;
#ifdef MURM_EXT_HOST
    return active->stage[active->draw];
#else
    return active->packed ? active->packed : active->vram+active->draw*FRANK_GFX_BYTES;
#endif
}
/* Frank packed pixels are MSB-first; VGA plane words use the same
 * left-to-right bit order in each of the four individual plane bytes. */
static unsigned packed_get(const uint8_t *row,unsigned x,unsigned bpp)
{
    if(bpp==16)return (unsigned)row[2u*x] | ((unsigned)row[2u*x+1u]<<8);
    if(bpp==8)return row[x];
    if(bpp==4)return (row[x>>1]>>(4u-4u*(x&1u)))&15u;
    if(bpp==2)return (row[x>>2]>>(6u-2u*(x&3u)))&3u;
    return (row[x>>3]>>(7u-(x&7u)))&1u;
}
static void packed_put(uint8_t *row,unsigned x,unsigned bpp,unsigned c)
{
    if(bpp==16){row[2u*x]=(uint8_t)c;row[2u*x+1u]=(uint8_t)(c>>8);return;}
    if(bpp==8){row[x]=(uint8_t)c;return;}
    unsigned log=bpp==4?1u:bpp==2?2u:3u;
    unsigned shift=8u-bpp-(x&((1u<<log)-1u))*bpp,mask=((1u<<bpp)-1u)<<shift;
    uint8_t *p=row+(x>>log);
    *p=(uint8_t)((*p&~mask)|((c<<shift)&mask));
}
/* Convert eight pixels to four interleaved plane bytes. Each byte of
 * source at 4bpp contains two pixels: spread its nibbles into plane pairs. */
static uint32_t pair_planes(unsigned v)
{
    uint32_t a=v>>4,b=v&15u;
    a=(a|(a<<14))&0x00030003u; a=(a|(a<<7))&0x01010101u;
    b=(b|(b<<14))&0x00030003u; b=(b|(b<<7))&0x01010101u;
    return (a<<1)|b;
}
static uint32_t plane_word(const uint8_t *p,unsigned bpp)
{
    if(bpp==1)return p[0];
    if(bpp==4)return (pair_planes(p[0])<<6)|(pair_planes(p[1])<<4)|
                     (pair_planes(p[2])<<2)|pair_planes(p[3]);
    uint32_t v=0;
    for(unsigned k=0;k<8;++k){
        unsigned c=packed_get(p,k,bpp),bit=7u-k;
        v|=((c&1u)<<bit)|((c&2u)<<(bit+7u));
    }
    return v;
}
/* APP pixels are LSB-first and 16-bit colors are RGB555. Keep the
 * application buffer unchanged, converting only at the scanout boundary. */
static bool pm_low4(const FrankGfx *g)
{
    return g->pm_layout && g->w==FRANK_GFX_W && g->bpp==4;
}
#ifdef MURM_EXT_HOST
static unsigned swap_rb555(unsigned c)
{
    return ((c&31u)<<10)|(c&0x03e0u)|((c>>10)&31u);
}
#endif
static uint32_t scanout_plane_word(const FrankGfx *g,const uint8_t *p)
{
    if(!g->pm_layout)return plane_word(p,(unsigned)g->bpp);
    if(g->bpp==1){
        unsigned v=p[0];
        v=((v&0x55u)<<1)|((v>>1)&0x55u);
        v=((v&0x33u)<<2)|((v>>2)&0x33u);
        return ((v&15u)<<4)|(v>>4);
    }
    uint8_t msb[4];
    for(unsigned i=0;i<4;++i)msb[i]=(uint8_t)((p[i]<<4)|(p[i]>>4));
    return plane_word(msb,4);
}
static void pm_expand4(uint8_t *dst,const uint8_t *src,size_t bytes)
{
    for(size_t i=0;i<bytes;++i){dst[2*i]=src[i]&15u;dst[2*i+1]=src[i]>>4;}
}
#ifndef MURM_EXT_HOST
static void packed_publish(FrankGfx *g)
{
    if(!g->packed)return;
    for(int y=0;y<g->h;++y){
        size_t off=(size_t)y*g->pitch;
        const uint8_t *row=g->packed+off;
        uint8_t *old;
        if(g->bpp==8){
            /* Resident rows are their own last published image. Only the
             * two bands sharing VRAM need a separate copy in PSRAM. */
            if(frank_indexed_cached((unsigned)y)){
                unsigned band=y>=240;
                unsigned slot=(unsigned)y-FRANK_GFX_BAND_START-band*FRANK_GFX_HALF_ROWS;
                old=g->packed_sent+band*FRANK_GFX_BAND_BYTES+slot*640u;
            }else old=g->vram+off;
        }else old=g->packed_sent+off;
        if(!memcmp(row,old,(size_t)g->pitch))continue;
        if(pm_low4(g)){
            pm_expand4(g->vram+2u*off,row,(size_t)g->pitch);
        }else if(g->pm_layout && g->bpp==16){
            uint8_t *dst=g->vram+off;
            /* Two little-endian RGB555 pixels per word. */
            for(int x=0;x<g->pitch;x+=4){
                uint32_t pair;
                memcpy(&pair,row+x,4);
                pair=((pair&0x001f001fu)<<10)|(pair&0x03e003e0u)|((pair&0x7c007c00u)>>10);
                memcpy(dst+x,&pair,4);
            }
        }else if(g->bpp!=8){
            uint32_t *dst=(uint32_t *)(g->vram+(size_t)y*g->w/2u);
            for(int x=0;x<g->w/8;++x)dst[x]=scanout_plane_word(g,row+x*g->bpp);
        }
        memcpy(old,row,(size_t)g->pitch);
    }
    g->last_packed_publish=time_us_32();
}
void frank_gfx_service(void)
{
    FrankGfx *g=active;
    if(g && g==visible && g->packed && !terminate_requested() &&
       (uint32_t)(time_us_32()-g->last_packed_publish)>=16667u)packed_publish(g);
}
#endif
#ifdef MURM_EXT_HOST
/* All buffers have process lifetime and are allocated only on demand.
 * sent[] is the last queued image, not the original VRAM backup. The
 * ordered FIFO copies source bytes before returning to the application. */
static void free_page(FrankGfx *g,unsigned i)
{
    if(g->stage[i])arm_native_app_free(g->stage[i]);
    if(g->sent[i])arm_native_app_free(g->sent[i]);
    if(g->backup[i])arm_native_app_free(g->backup[i]);
    g->stage[i]=g->sent[i]=g->backup[i]=NULL;
}
static bool alloc_page(FrankGfx *g,unsigned i)
{
    size_t bytes=(size_t)g->pitch*g->h;
    g->stage[i]=frank_gfx_psram_alloc(bytes);
    g->sent[i]=frank_gfx_psram_alloc(bytes);
    g->backup[i]=frank_gfx_psram_alloc(g->physical);
    if(!g->stage[i] || !g->sent[i] || !g->backup[i] ||
       !frank_bios_gfx_remote_read(i*g->physical,g->backup[i],g->physical)) {free_page(g,i);return false;}
    if(g->bpp!=8)memset(g->sent[i],255,bytes); /* initial zero frame must be sent */
    else memcpy(g->sent[i],g->backup[i],bytes);
    return true;
}
static bool publish(FrankGfx *g,unsigned i)
{
    /* Coalesce consecutive changed rows. No transfer for an unchanged
     * frame, even when the app wrote directly to its framebuffer. */
    uint8_t *p=g->stage[i],*old=g->sent[i];
    size_t bytes=(size_t)g->pitch*g->h, pitch=(size_t)g->pitch;
    if(pm_low4(g)){
        uint8_t row[FRANK_GFX_W];
        for(int y=0;y<g->h;++y){
            size_t off=(size_t)y*pitch;
            if(!memcmp(p+off,old+off,pitch))continue;
            pm_expand4(row,p+off,pitch);
            if(!frank_bios_gfx_remote_write(i*g->physical+2u*off,row,2u*pitch))return false;
            memcpy(old+off,p+off,pitch);
        }
    }else if(g->bpp<8){
        uint32_t planes[100];
        for(int y=0;y<g->h;++y){
            size_t off=(size_t)y*pitch;
            if(!memcmp(p+off,old+off,pitch))continue;
            for(int x=0;x<g->w/8;++x)planes[x]=scanout_plane_word(g,p+off+x*g->bpp);
            if(!frank_bios_gfx_remote_write(i*g->physical+(size_t)y*g->w/2u,planes,(size_t)g->w/2u))return false;
            memcpy(old+off,p+off,pitch);
        }
    }else if(g->bpp==16){
        /* Standard VBE RGB565 on SLAVE, Frank BGR555 in the app.
         * Replicate the green MSB into bit 0; this preserves all 15 bits. */
        uint16_t rgb[320];
        for(int y=0;y<g->h;++y){
            size_t off=(size_t)y*pitch;
            if(!memcmp(p+off,old+off,pitch))continue;
            for(int x=0;x<g->w;++x){
                unsigned c=packed_get(p+off,x,16);
                if(g->pm_layout)c=swap_rb555(c);
                unsigned green=(c>>5)&31u;
                rgb[x]=(uint16_t)(((c&31u)<<11)|(green<<6)|((green>>4)<<5)|((c>>10)&31u));
            }
            if(!frank_bios_gfx_remote_write(i*g->physical+off,rgb,pitch))return false;
            memcpy(old+off,p+off,pitch);
        }
    }else for(size_t off=0;off<bytes;) {
        if(!memcmp(p+off,old+off,pitch)){off+=pitch;continue;}
        size_t end=off+pitch;
        while(end<bytes && memcmp(p+end,old+end,pitch))end+=pitch;
        if(!frank_bios_gfx_remote_write(i*g->physical+off,p+off,end-off))return false;
        memcpy(old+off,p+off,end-off);off=end;
    }
    g->last_publish=time_us_32();
    return true;
}
void frank_gfx_service(void)
{
    FrankGfx *g=active;
    if(!g || visible!=g || g->busy || g->doubled || terminate_requested())return;
    if((uint32_t)(time_us_32()-g->last_publish)<16667u)return;
    g->busy=true;(void)publish(g,0);g->busy=false;
}
#endif
static void fk_gfx_close(void)
{
    FrankGfx *g=active;
    if(!g || visible!=g)return;
#ifndef MURM_EXT_HOST
    if(g->packed && g->bpp==8)frank_bios_gfx_set_bands(NULL);
#endif
    /* Video memory is owned by the existing VGA device, not by the app.
       Restore every byte touched, including plane-2 font data. */
    for(unsigned i=0;i<2;++i)if(g->backup[i]) {
#ifdef MURM_EXT_HOST
        (void)frank_bios_gfx_remote_write(i*g->physical,g->backup[i],g->physical);
#else
        memcpy(g->vram+i*g->physical,g->backup[i],g->physical);
#endif
    }
    frank_bios_gfx_leave(&g->video);
    visible=NULL;
    for(unsigned i=0;i<2;++i) {
#ifdef MURM_EXT_HOST
        free_page(g,i);
#else
        if(g->backup[i]){arm_native_app_free(g->backup[i]);g->backup[i]=NULL;}
#endif
    }
#ifdef MURM_EXT_HOST
    g->busy=false;
#else
    if(g->packed)arm_native_app_free(g->packed);
    if(g->packed_sent)arm_native_app_free(g->packed_sent);
    g->packed=g->packed_sent=NULL;
#endif
    g->vram=NULL;g->capacity=0;g->draw=0;g->doubled=false;
}
static void *gfx_open_layout(int w,int h,int bpp,bool pm_layout)
{
    FrankGfx *g=active;
    if(!g || (visible && visible!=g))return NULL;
    bool direct=w==FRANK_GFX_W && h==FRANK_GFX_H && (bpp==8 || bpp==16);
    bool planar=((w==640 && h==480) || (w==800 && h==600)) &&
                (bpp==1 || bpp==2 || bpp==4);
    bool indexed=w==640 && h==480 && bpp==8;
    bool low4=pm_layout && w==FRANK_GFX_W && h==FRANK_GFX_H && bpp==4;
    if(!direct && !planar && !indexed && !low4)return NULL;
    if(visible==g)fk_gfx_close();
    g->pm_layout=pm_layout;
    g->w=w;g->h=h;g->bpp=bpp;g->pitch=w*bpp/8;
    size_t capacity=0;
    uint8_t *vram=frank_bios_gfx_buffer(&capacity);
    size_t bytes=(size_t)g->pitch*h;
    g->physical=low4?2u*bytes:planar?PLANAR_BYTES(g):bytes;
    int scan_bpp=low4?8:bpp;
#ifndef MURM_EXT_HOST
    if(indexed)g->physical=FRANK_GFX_INDEXED_SRAM;
#endif
#ifdef MURM_EXT_HOST
    (void)vram;
    if(capacity<g->physical || !alloc_page(g,0))return NULL;
    if(!frank_bios_gfx_enter(&g->video,w,h,scan_bpp)){free_page(g,0);return NULL;}
    g->capacity=capacity;g->draw=0;g->busy=true;visible=g;
    memset(g->stage[0],0,bytes);
    if(!publish(g,0) || !wait_frame()){fk_gfx_close();return NULL;}
    g->busy=false;
    return buffer();
#else
    if(planar || indexed || low4 || (pm_layout && bpp==16)){
        if(!vram || capacity<g->physical)return NULL;
        size_t sent_bytes=indexed?2u*FRANK_GFX_BAND_BYTES:bytes;
        uint8_t *stage=frank_gfx_psram_alloc(bytes),*sent=frank_gfx_psram_alloc(sent_bytes);
        uint8_t *backup=frank_gfx_psram_alloc(g->physical);
        if(stage && sent && backup)memcpy(backup,vram,g->physical);
        if(!stage || !sent || !backup || !frank_bios_gfx_enter(&g->video,w,h,scan_bpp)){
            if(stage)arm_native_app_free(stage);
            if(sent)arm_native_app_free(sent);
            if(backup)arm_native_app_free(backup);
            return NULL;
        }
        g->vram=vram;g->capacity=capacity;g->backup[0]=backup;
        g->packed=stage;g->packed_sent=sent;g->draw=0;visible=g;
        memset(stage,0,bytes);memset(sent,0,sent_bytes);memset(vram,0,g->physical);
        if(indexed)frank_bios_gfx_set_bands(sent);
        g->last_packed_publish=time_us_32();
        if(!wait_frame()){fk_gfx_close();return NULL;}
        return stage;
    }
    if(!vram || capacity<bytes)return NULL;
    uint8_t *backup=pm_layout?frank_gfx_psram_alloc(bytes):arm_native_app_malloc(bytes);
    if(!backup)return NULL;
    memcpy(backup,vram,bytes);
    if(!frank_bios_gfx_enter(&g->video,w,h,scan_bpp)) {arm_native_app_free(backup);return NULL;}
    g->vram=vram;g->capacity=capacity;g->backup[0]=backup;g->draw=0;visible=g;
    memset(vram,0,bytes);
    /* Let the existing scanout latch the geometry before returning. */
    if(!wait_frame()) {fk_gfx_close();return NULL;}
    return vram;
#endif
}
static void *fk_gfx_open(int w,int h,int bpp)
{
    return gfx_open_layout(w,h,bpp,false);
}
static int fk_gfx_info(FrankGfxInfo *i)
{
    uint8_t *p=buffer();
    if(i) *i=p?(FrankGfxInfo){p,GW,GH,BPP,PITCH,
#ifdef MURM_EXT_HOST
                             1,
#else
                             active->packed!=NULL,
#endif
                             active->doubled}:(FrankGfxInfo){0};
    return p!=NULL;
}
static void *fk_gfx_buffer(void){return buffer();}
static void *fk_gfx_double(void)
{
    uint8_t *p=buffer();if(!p)return NULL;
    FrankGfx *g=active;
    if(g->pm_layout)return NULL;
    if(g->doubled)return p;
    if(BPP!=8 || GW!=320 || GH!=240)return NULL; /* existing page-flip geometry */
    if(g->capacity<2u*FRANK_GFX_BYTES)return NULL;
#ifdef MURM_EXT_HOST
    if(!alloc_page(g,1))return NULL;
    /* Finish publishing the original drawing page before hiding it. */
    if(!publish(g,0)){free_page(g,1);return NULL;}
    memcpy(g->stage[1],p,FRANK_GFX_BYTES);
    g->doubled=true;g->draw=1;
    return buffer();
#else
    uint8_t *backup=arm_native_app_malloc(FRANK_GFX_BYTES);
    if(!backup)return NULL;
    uint8_t *other=g->vram+FRANK_GFX_BYTES;
    memcpy(backup,other,FRANK_GFX_BYTES);
    memcpy(other,p,FRANK_GFX_BYTES);
    g->backup[1]=backup;g->doubled=true;g->draw=1;
    return other;
#endif
}
static void *fk_gfx_flip(void)
{
    uint8_t *p=buffer();if(!p)return NULL;
    FrankGfx *g=active;
#ifdef MURM_EXT_HOST
    g->busy=true;
    if(!publish(g,g->draw)){fk_gfx_close();return NULL;}
#else
    packed_publish(g);
#endif
    if(g->doubled)frank_bios_gfx_page(g->draw);
    /* The counter advances AFTER the CRTC address is latched. Taking the
       snapshot after the write also handles a write racing the latch. */
    if(!wait_frame()){fk_gfx_close();return NULL;}
    if(g->doubled)g->draw^=1u;
#ifdef MURM_EXT_HOST
    g->busy=false;
#endif
    return buffer();
}
static void gfx_vsync(uint32_t timeout)
{
#ifdef MURM_EXT_HOST
    FrankGfx *g=active;
    if(g && visible==g && !g->doubled){g->busy=true;(void)publish(g,0);g->busy=false;}
#else
    if(active && active==visible)packed_publish(active);
#endif
    (void)wait_frame_limit(timeout);
}
static void fk_gfx_vsync(void){gfx_vsync(100000u);}
static unsigned fk_frame_count(void){return frank_video_frame_count;}
static void fk_gfx_pace(void)
{
    frank_gfx_service();
}
static unsigned char *fk_gfx_mode(int w,int h)
{
    if(!w && !h){fk_gfx_close();return NULL;}
    return fk_gfx_open(w,h,8);
}
static void fk_gfx_palette(int index,unsigned rgb)
{
    if(buffer() && BPP!=16)frank_bios_gfx_palette((unsigned)index&255u,rgb&0xffffffu);
}
static unsigned fk_gfx_palette_get(int index)
{
    /* Store/return RGB555 precision, as upstream vid_gfx_palette_get().
       Reading the real DAC also reflects the default palette. */
    return buffer() && BPP!=16?frank_bios_gfx_palette_get((unsigned)index&255u):0;
}
/* PicoMite SDK MODE 1..5, as implemented in frank-dev src/app/app.c.
 * This borrows the same VGA lease as an ELF application. No new scanout. */
int frank_gfx_app_mode(int mode,int depth,pmapp_video *v)
{
    static const uint8_t depths[]={0,1,4,4,16,8};
    if(!v || mode<1 || mode>5 || depth!=depths[mode])return -1;
    int w=(mode==1 || mode==3)?640:320,h=w==640?480:240;
    uint8_t *fb=gfx_open_layout(w,h,depth,true);
    if(!fb){*v=(pmapp_video){0};return -4;}
    if(depth==1){fk_gfx_palette(0,0);fk_gfx_palette(1,0xffffffu);}
    else if(depth==4){
        for(unsigned i=0;i<16;++i)fk_gfx_palette((int)i,
            (i&8u?0xff0000u:0u)|(((i>>1)&3u)*85u<<8)|(i&1u?255u:0u));
    }else if(depth==8){
        for(unsigned i=0;i<256;++i)fk_gfx_palette((int)i,
            ((i>>5)*255u/7u<<16)|(((i>>2)&7u)*255u/7u<<8)|((i&3u)*85u));
    }
    *v=(pmapp_video){fb,(uint32_t)w,(uint32_t)h,(uint32_t)(w*depth/8),(uint32_t)depth,1};
    return 0;
}
int frank_gfx_app_palette(int start,int count,const uint8_t *rgb)
{
    if(!buffer() || !active->pm_layout || BPP==16 || start<0 || count<0)return -1;
    int limit=1<<BPP;
    if(start>limit || count>limit-start || (count && !rgb))return -1;
    for(int i=0;i<count;++i,rgb+=3)fk_gfx_palette(start+i,
        ((unsigned)rgb[0]<<16)|((unsigned)rgb[1]<<8)|rgb[2]);
    return 0;
}
void frank_gfx_app_wait(void){gfx_vsync(50000u);}
void frank_gfx_app_size(int *w,int *h)
{
    bool gfx=buffer() && active->pm_layout;
    *w=gfx?GW:640;*h=gfx?GH:480;
}
static bool inside(int64_t x,int64_t y){return x>=0 && x<GW && y>=0 && y<GH;}
static void pixel(uint8_t *p,int64_t x,int64_t y,int c){if(inside(x,y))packed_put(p+(size_t)y*PITCH,(unsigned)x,BPP,(unsigned)c);}
static void fk_gfx_pixel(int x,int y,int c){uint8_t *p=buffer();if(p)pixel(p,x,y,c);}
static int fk_gfx_get(int x,int y){uint8_t *p=buffer();return p && inside(x,y)?(int)packed_get(p+(size_t)y*PITCH,(unsigned)x,BPP):-1;}
static unsigned byte_pattern(unsigned c)
{
    if(BPP==8)return c&255u;
    if(BPP==4)return (c&15u)*0x11u;
    if(BPP==2)return (c&3u)*0x55u;
    return (c&1u)?255u:0u;
}
/* The single-buffer BGR555 path draws into live VRAM. Cache the count
 * before writing and fill eight pairs per iteration. memcpy keeps byte
 * buffers alias-safe, including spans beginning on an odd pixel. */
static inline void fill16(uint8_t *p, size_t count, uint16_t c)
{
    uint32_t pair=(uint32_t)c*0x10001u;
    if(((uintptr_t)p&2u) && count){
        memcpy(p,&c,2);p+=2;--count;
    }
    while(count>=16u){
        for(unsigned i=0;i<8u;++i)memcpy(p+4u*i,&pair,4);
        p+=32;count-=16;
    }
    while(count>=2u){memcpy(p,&pair,4);p+=4;count-=2;}
    if(count)memcpy(p,&c,2);
}
static void fk_gfx_clear(int c)
{
    uint8_t *p=buffer();if(!p)return;
    if(BPP==16){
        fill16(p,(size_t)GW*GH,(uint16_t)c);
    }else memset(p,(int)byte_pattern(c),(size_t)PITCH*GH);
}
static void hline(uint8_t *p,int64_t a,int64_t b,int64_t y,int c)
{
    if(y<0 || y>=GH)return;
    if(a>b){int64_t t=a;a=b;b=t;}
    if(a<0)a=0;
    if(b>=GW)b=GW-1;
    if(a>b)return;
    uint8_t *row=p+y*PITCH;
    if(BPP==16){fill16(row+2u*(unsigned)a,(size_t)(b-a+1),(uint16_t)c);return;}
    if(BPP==8){memset(row+a,c,(size_t)(b-a+1));return;}
    unsigned ppb=8u/BPP;
    while(a<=b && (a&(ppb-1u)))packed_put(row,(unsigned)a++,BPP,(unsigned)c);
    size_t bytes=(size_t)(b-a+1)/ppb;
    if(bytes){memset(row+a/ppb,(int)byte_pattern(c),bytes);a+=(int64_t)bytes*ppb;}
    while(a<=b)packed_put(row,(unsigned)a++,BPP,(unsigned)c);
}
static void vline(uint8_t *p,int64_t x,int64_t a,int64_t b,int c)
{
    if(x<0 || x>=GW)return;
    if(a>b){int64_t t=a;a=b;b=t;}
    if(a<0)a=0;
    if(b>=GH)b=GH-1;
    for(;a<=b;++a)packed_put(p+a*PITCH,(unsigned)x,BPP,(unsigned)c);
}
/* Clip first, then Bresenham. Use floating point only for off-screen ends
 * to avoid signed-overflow in the intersection of arbitrary int inputs. */
static unsigned outcode(double x,double y)
{return (x<0?1u:x>GW-1?2u:0u)|(y<0?4u:y>GH-1?8u:0u);}
static bool clipline(int *a,int *b,int *c,int *d)
{
    double x0=*a,y0=*b,x1=*c,y1=*d;
    for(unsigned i=0;i<8;++i){
        unsigned u=outcode(x0,y0),v=outcode(x1,y1);
        if(!(u|v)){*a=(int)x0;*b=(int)y0;*c=(int)x1;*d=(int)y1;return true;}
        if(u&v)return false;
        unsigned o=u?u:v;double x,y;
        if(o&4){y=0;x=x0+(x1-x0)*(y-y0)/(y1-y0);}
        else if(o&8){y=GH-1;x=x0+(x1-x0)*(y-y0)/(y1-y0);}
        else if(o&1){x=0;y=y0+(y1-y0)*(x-x0)/(x1-x0);}
        else{x=GW-1;y=y0+(y1-y0)*(x-x0)/(x1-x0);}
        if(u){x0=x;y0=y;}else{x1=x;y1=y;}
    }
    return false;
}
static void fk_gfx_line(int x0,int y0,int x1,int y1,int c)
{
    uint8_t *p=buffer();if(!p)return;
    if(y0==y1){hline(p,x0,x1,y0,c);return;}
    if(x0==x1){vline(p,x0,y0,y1,c);return;}
    if(!clipline(&x0,&y0,&x1,&y1))return;
    int dx=x1>x0?x1-x0:x0-x1,dy=y1>y0?y0-y1:y1-y0;
    int sx=x0<x1?1:-1,sy=y0<y1?1:-1,e=dx+dy;
    for(;;){pixel(p,x0,y0,c);if(x0==x1 && y0==y1)break;int t=2*e;if(t>=dy){e+=dy;x0+=sx;}if(t<=dx){e+=dx;y0+=sy;}}
}
static void fk_gfx_fill(int x,int y,int w,int h,int c)
{
    uint8_t *p=buffer();if(!p || w<=0 || h<=0)return;
    int64_t end=(int64_t)y+h;
    if(end>GH)end=GH;
    for(int64_t r=y<0?0:y;r<end;++r)hline(p,x,(int64_t)x+w-1,r,c);
}
static void fk_gfx_rect(int x,int y,int w,int h,int c)
{
    uint8_t *p=buffer();if(!p || w<=0 || h<=0)return;
    int64_t x1=(int64_t)x+w-1,y1=(int64_t)y+h-1;
    hline(p,x,x1,y,c);hline(p,x,x1,y1,c);vline(p,x,y,y1,c);vline(p,x1,y,y1,c);
}
static void circle(int cx,int cy,int r,int c,bool filled)
{
    uint8_t *p=buffer();if(!p || r<0)return;
    if((int64_t)cx+r<0 || (int64_t)cy+r<0 || (int64_t)cx-r>=GW || (int64_t)cy-r>=GH)return;
    if(r>4096){
        /* Bound work for extreme radii; exact squared distance for the
           filled circle, one-pixel annulus for the outline. */
        uint64_t rr=(uint64_t)r*r,lo=rr-(unsigned)r,hi=rr+(unsigned)r;
        for(int y=0;y<GH;++y)for(int x=0;x<GW;++x){
            int64_t a=(int64_t)x-cx,b=(int64_t)y-cy;
            uint64_t n=(uint64_t)(a*a)+(uint64_t)(b*b);
            if(filled?n<=rr:n>=lo && n<=hi)pixel(p,x,y,c);
        }
        return;
    }
    int x=r,y=0,e=1-r;
    int64_t a=cx,b=cy;
    while(x>=y){
        if(filled){hline(p,a-x,a+x,b+y,c);hline(p,a-x,a+x,b-y,c);hline(p,a-y,a+y,b+x,c);hline(p,a-y,a+y,b-x,c);}
        else{pixel(p,a+x,b+y,c);pixel(p,a-x,b+y,c);pixel(p,a+x,b-y,c);pixel(p,a-x,b-y,c);pixel(p,a+y,b+x,c);pixel(p,a-y,b+x,c);pixel(p,a+y,b-x,c);pixel(p,a-y,b-x,c);}
        ++y;if(e<0)e+=2*y+1;else{--x;e+=2*(y-x)+1;}
    }
}
static void fk_gfx_circle(int x,int y,int r,int c){circle(x,y,r,c,false);}
static void fk_gfx_disc(int x,int y,int r,int c){circle(x,y,r,c,true);}
static void fk_gfx_blit(int x,int y,int w,int h,const void *src,int pitch,int key)
{
    uint8_t *p=buffer();if(!p || !src || w<=0 || h<=0 || pitch<=0)return;
    unsigned step=BPP==16?2u:1u;
    uint64_t rowbytes=(uint64_t)(unsigned)w*step;
    if(rowbytes>(unsigned)pitch || (uint64_t)(h-1)*(unsigned)pitch+rowbytes>SIZE_MAX)return;
    int64_t i0=x<0?-(int64_t)x:0,j0=y<0?-(int64_t)y:0,i1=w,j1=h;
    if((int64_t)x+i1>GW)i1=(int64_t)GW-x;
    if((int64_t)y+j1>GH)j1=(int64_t)GH-y;
    if(i0>=i1 || j0>=j1)return;
    for(int64_t j=j0;j<j1;++j){
        const uint8_t *s=(const uint8_t *)src+(size_t)j*(size_t)pitch+(size_t)i0*step;
        uint8_t *d=p+((int64_t)y+j)*PITCH;
        size_t n=(size_t)(i1-i0);
        unsigned dx=(unsigned)(x+i0);
        if((BPP==8 || BPP==16) && key<0)memmove(d+(size_t)dx*step,s,n*step);
        else for(size_t i=0;i<n;++i){
            unsigned c=packed_get(s,(unsigned)i,step*8u);
            if((int)c!=key)packed_put(d,dx+(unsigned)i,BPP,c);
        }
    }
}
static int fk_gfx_text(int x,int y,const char *s,int fg,int bg)
{
    uint8_t *p=buffer();if(!p || !s)return 0;
    int n=0;uint32_t cp;
    while(*s && n<INT_MAX-8){
        cp=frank_text_next_utf8(&s);
        const uint8_t *rows=cp<128 ? font_8x16+cp*16u : frank_unicode_rows(cp);
        for(unsigned r=0;r<16;++r){
            uint8_t bits=rows[r];
            for(unsigned k=0;k<8;++k){
                int64_t xx=(int64_t)x+n+k,yy=(int64_t)y+r;
                /* Built-in font_8x16 rows are LSB-first. */
                if(bits&(1u<<k))pixel(p,xx,yy,fg);else if(bg>=0)pixel(p,xx,yy,bg);
            }
        }
        n+=8;
    }
    return n;
}
/* Raster transforms use the same packed source format as the screen.
 * Source and destination are separate images, as in the Frank API. The
 * caller owns the source storage (WARPH can select rows beyond screen height). */
static bool raster_source(const void *src,int w,int h,int pitch)
{
    if(!src || w<=0 || h<=0 || pitch<=0)return false;
    uint64_t row=((uint64_t)(unsigned)w*BPP+7u)/8u;
    return row<=(unsigned)pitch && (uint64_t)(h-1)*(unsigned)pitch+row<=SIZE_MAX;
}
static unsigned wrap_coord(int64_t v,unsigned n)
{
    if((uint64_t)v<n)return (unsigned)v;
    if(!(n&(n-1u)))return (unsigned)((uint64_t)v&(n-1u));
    if(v>=INT_MIN && v<=INT_MAX){
        int r=(int)v%(int)n;
        return (unsigned)(r<0?r+(int)n:r);
    }
    int64_t r=v%(int64_t)n;
    return (unsigned)(r<0?r+n:r);
}
static void fk_gfx_warp_h(const void *src,int pitch,const short *dx,const short *sy,int key)
{
    uint8_t *p=buffer();
    if(!p || !src || pitch<PITCH)return;
    for(int y=0;y<GH;++y){
        int r=sy?sy[y]:y;
        if(r<0 || (uint64_t)(unsigned)r*(unsigned)pitch+PITCH>SIZE_MAX)continue;
        unsigned d=dx?wrap_coord(dx[y],GW):0;
        const uint8_t *s=(const uint8_t *)src+(size_t)r*(size_t)pitch;
        uint8_t *out=p+y*PITCH;
        unsigned n=GW-d;
        if(BPP!=8){
            for(unsigned x=0;x<(unsigned)GW;++x){
                unsigned c=packed_get(s,x<n?x+d:x-n,BPP);
                if((int)c!=key)packed_put(out,x,BPP,c);
            }
        }else if(key<0 || key>255){
            memcpy(out,s+d,n);
            if(d)memcpy(out+n,s,d);
        }else{
            for(unsigned x=0;x<n;++x)if(s[x+d]!=key)out[x]=s[x+d];
            for(unsigned x=0;x<d;++x)if(s[x]!=key)out[n+x]=s[x];
        }
    }
}
static void fk_gfx_warp_v(const void *src,int pitch,const short *dy,int key)
{
    uint8_t *p=buffer();
    if(!p || !dy || !raster_source(src,GW,GH,pitch))return;
    /* Normalize each column once. This avoids division per pixel. */
    uint16_t row[GW];
    for(unsigned x=0;x<(unsigned)GW;++x)row[x]=(uint16_t)wrap_coord(-(int64_t)dy[x],GH);
    for(unsigned y=0;y<(unsigned)GH;++y){
        uint8_t *out=p+y*PITCH;
        for(unsigned x=0;x<(unsigned)GW;++x){
            unsigned c=packed_get((const uint8_t *)src+(size_t)row[x]*(size_t)pitch,x,BPP);
            if((int)c!=key)packed_put(out,x,BPP,c);
            if(++row[x]==(unsigned)GH)row[x]=0;
        }
    }
}
/* Arithmetic right shift gives floor for negative 16.16 values on GCC/ARM.
 * Keep the full intermediate in 64 bits: clipping x0=INT_MIN and arbitrary
 * signed coefficients must not overflow, unlike a 32-bit accumulation. */
static void raster_span(uint8_t *p,int y,int x0,int x1,const uint8_t *src,int sw,int sh,int pitch,
                        int64_t u,int64_t v,int du,int dv,int key,int wrap)
{
    if(y<0 || y>=GH || x0>=x1 || x1<=0 || x0>=GW)return;
    if(x0<0){u+=(int64_t)du*-(int64_t)x0;v+=(int64_t)dv*-(int64_t)x0;x0=0;}
    if(x1>GW)x1=GW;
    uint8_t *out=p+y*PITCH;
    for(int x=x0;x<x1;++x,u+=du,v+=dv){
        int64_t sx=u>>16,sy=v>>16;
        if(wrap){sx=wrap_coord(sx,(unsigned)sw);sy=wrap_coord(sy,(unsigned)sh);}
        else if((uint64_t)sx>=(unsigned)sw || (uint64_t)sy>=(unsigned)sh)continue;
        unsigned c=packed_get(src+(size_t)sy*(size_t)pitch,(unsigned)sx,BPP);
        if((int)c!=key)packed_put(out,(unsigned)x,BPP,c);
    }
}
static void fk_gfx_affine(const void *src,int sw,int sh,int pitch,const int *m,int key,int wrap)
{
    uint8_t *p=buffer();
    if(!p || !m || !raster_source(src,sw,sh,pitch))return;
    for(int y=0;y<GH;++y)
        raster_span(p,y,0,GW,src,sw,sh,pitch,
                    (int64_t)m[1]*y+m[2],(int64_t)m[4]*y+m[5],m[0],m[3],key,wrap);
}
static void fk_gfx_rotozoom(const void *src,int sw,int sh,int pitch,int sx,int sy,int deg,int zoom,
                           int cx,int cy,int key,int wrap)
{
    if(!buffer() || zoom<=0 || !raster_source(src,sw,sh,pitch))return;
    double a=(deg%360)*3.14159265358979323846/180.0,z=1000.0/zoom;
    /* Quantize the basis first, then derive translation in fixed point.
       This keeps the requested pivot exact even at 90-degree rotations. */
    int c=(int)(cos(a)*z*65536.0),s=(int)(sin(a)*z*65536.0);
    int64_t u=(int64_t)sx*65536-(int64_t)c*cx-(int64_t)s*cy;
    int64_t v=(int64_t)sy*65536+(int64_t)s*cx-(int64_t)c*cy;
    if(u<INT_MIN || u>INT_MAX || v<INT_MIN || v>INT_MAX)return;
    int m[6]={c,s,(int)u,-s,c,(int)v};
    fk_gfx_affine(src,sw,sh,pitch,m,key,wrap);
}
static void fk_gfx_span(const void *src,int sw,int sh,int pitch,int y0,int n,const int *rows,int key,int wrap)
{
    uint8_t *p=buffer();
    if(!p || !rows || n<=0 || !raster_source(src,sw,sh,pitch))return;
    int64_t first=y0<0?-(int64_t)y0:0,last=n;
    if((int64_t)y0+last>GH)last=(int64_t)GH-y0;
    if(first>=last || (uint64_t)last*6u*sizeof(*rows)>SIZE_MAX)return;
    for(int64_t i=first;i<last;++i){
        const int *r=rows+(size_t)i*6u;
        raster_span(p,(int)((int64_t)y0+i),r[0],r[1],src,sw,sh,pitch,r[2],r[3],r[4],r[5],key,wrap);
    }
}

int frank_gfx_run(int (*body)(void *),void *opaque)
{
    FrankGfx g={0};FrankGfx *saved=active;active=&g;
    int rc=body(opaque);fk_gfx_close();active=saved;return rc;
}
#define X(f) {#f,(void *)(f)}
static const struct {const char *name;void *addr;} exports[]={
    X(fk_gfx_open),X(fk_gfx_close),X(fk_gfx_info),X(fk_gfx_double),X(fk_gfx_flip),X(fk_gfx_buffer),
    X(fk_gfx_palette),X(fk_gfx_palette_get),X(fk_gfx_vsync),X(fk_frame_count),X(fk_gfx_pace),X(fk_gfx_mode),
    X(fk_gfx_clear),X(fk_gfx_pixel),X(fk_gfx_get),X(fk_gfx_line),X(fk_gfx_rect),X(fk_gfx_fill),
    X(fk_gfx_circle),X(fk_gfx_disc),X(fk_gfx_blit),X(fk_gfx_text),
    X(fk_gfx_warp_h),X(fk_gfx_warp_v),X(fk_gfx_affine),X(fk_gfx_rotozoom),X(fk_gfx_span),
};
#undef X
uintptr_t frank_gfx_lookup(const char *name)
{
    if(name)for(size_t i=0;i<sizeof exports/sizeof exports[0];++i)if(!strcmp(name,exports[i].name))return (uintptr_t)exports[i].addr;
    return 0;
}
#else
uintptr_t frank_gfx_lookup(const char *name){(void)name;return 0;}
int frank_gfx_run(int (*body)(void *),void *opaque){return body(opaque);}
bool frank_gfx_active(void){return false;}
void frank_gfx_service(void){}
#endif
