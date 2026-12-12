/* Frank graphics ABI: frank-dev fk.h / src/api/gfx.c,
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>.
 * Stage 4a uses native VGA Mode X, not a private scanout driver. */
#include <pico.h>
#include "frank_gfx.h"
#if defined(PICO_RP2350) && PICO_RP2350
#include <pico/time.h>
#include <limits.h>
#include <math.h>
#include <string.h>
#include "frank_text.h"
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
    size_t capacity;
    unsigned draw;
    bool doubled;
#ifdef MURM_EXT_HOST
    uint8_t *stage[2], *sent[2];
    uint32_t last_publish;
    bool busy;
#endif
} FrankGfx;
static FrankGfx *active, *visible;
bool frank_gfx_active(void) { return visible!=NULL; }

static bool wait_frame(void)
{
#ifdef MURM_EXT_HOST
    /* Observe a complete new SLAVE blanking interval. The scanout latches
     * the requested page during blank; don't reuse the old page too early. */
    if(active && active==visible) {
        FrankGfx *g=active;
        bool was_busy=g->busy;g->busy=true;
        uint32_t start=time_us_32();
        unsigned phase=(frank_bios_gfx_remote_status()&1u)?0u:1u;
        while(phase<3 && !terminate_requested() && (uint32_t)(time_us_32()-start)<=100000u) {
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
        if(terminate_requested() || (uint32_t)(time_us_32()-start)>100000u)return false;
        (void)arm_elf_yield();
    }
    return !terminate_requested();
}
static uint8_t *buffer(void)
{
    if(!active || active!=visible)return NULL;
#ifdef MURM_EXT_HOST
    return active->stage[active->draw];
#else
    return active->vram+active->draw*FRANK_GFX_BYTES;
#endif
}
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
    g->stage[i]=frank_gfx_psram_alloc(FRANK_GFX_BYTES);
    g->sent[i]=frank_gfx_psram_alloc(FRANK_GFX_BYTES);
    g->backup[i]=frank_gfx_psram_alloc(FRANK_GFX_BYTES);
    if(!g->stage[i] || !g->sent[i] || !g->backup[i] ||
       !frank_bios_gfx_remote_read(i,g->backup[i])) {free_page(g,i);return false;}
    memcpy(g->sent[i],g->backup[i],FRANK_GFX_BYTES);
    return true;
}
static bool publish(FrankGfx *g,unsigned i)
{
    /* Coalesce consecutive changed rows. No transfer for an unchanged
     * frame, even when the app wrote directly to its framebuffer. */
    uint8_t *p=g->stage[i],*old=g->sent[i];
    for(size_t off=0;off<FRANK_GFX_BYTES;) {
        if(!memcmp(p+off,old+off,FRANK_GFX_W)){off+=FRANK_GFX_W;continue;}
        size_t end=off+FRANK_GFX_W;
        while(end<FRANK_GFX_BYTES && memcmp(p+end,old+end,FRANK_GFX_W))end+=FRANK_GFX_W;
        if(!frank_bios_gfx_remote_write(i,off,p+off,end-off))return false;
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
    /* Video memory is owned by the existing VGA device, not by the app.
       Restore every byte touched, including plane-2 font data. */
    for(unsigned i=0;i<2;++i)if(g->backup[i]) {
#ifdef MURM_EXT_HOST
        (void)frank_bios_gfx_remote_write(i,0,g->backup[i],FRANK_GFX_BYTES);
#else
        memcpy(g->vram+i*FRANK_GFX_BYTES,g->backup[i],FRANK_GFX_BYTES);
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
#endif
    g->vram=NULL;g->capacity=0;g->draw=0;g->doubled=false;
}
static void *fk_gfx_open(int w,int h,int bpp)
{
    FrankGfx *g=active;
    if(!g || w!=FRANK_GFX_W || h!=FRANK_GFX_H || bpp!=8 || (visible && visible!=g))return NULL;
    if(visible==g)fk_gfx_close();
    size_t capacity=0;
    uint8_t *vram=frank_bios_gfx_buffer(&capacity);
#ifdef MURM_EXT_HOST
    (void)vram;
    if(capacity<FRANK_GFX_BYTES || !alloc_page(g,0))return NULL;
    if(!frank_bios_gfx_enter(&g->video)){free_page(g,0);return NULL;}
    g->capacity=capacity;g->draw=0;g->busy=true;visible=g;
    memset(g->stage[0],0,FRANK_GFX_BYTES);
    if(!publish(g,0) || !wait_frame()){fk_gfx_close();return NULL;}
    g->busy=false;
    return buffer();
#else
    if(!vram || capacity<FRANK_GFX_BYTES)return NULL;
    uint8_t *backup=arm_native_app_malloc(FRANK_GFX_BYTES);
    if(!backup)return NULL;
    memcpy(backup,vram,FRANK_GFX_BYTES);
    if(!frank_bios_gfx_enter(&g->video)) {arm_native_app_free(backup);return NULL;}
    g->vram=vram;g->capacity=capacity;g->backup[0]=backup;g->draw=0;visible=g;
    memset(vram,0,FRANK_GFX_BYTES);
    /* Let the existing scanout latch the geometry before returning. */
    if(!wait_frame()) {fk_gfx_close();return NULL;}
    return vram;
#endif
}
static int fk_gfx_info(FrankGfxInfo *i)
{
    uint8_t *p=buffer();
    if(i) *i=p?(FrankGfxInfo){p,FRANK_GFX_W,FRANK_GFX_H,8,FRANK_GFX_W,
#ifdef MURM_EXT_HOST
                             1,
#else
                             0,
#endif
                             active->doubled}:(FrankGfxInfo){0};
    return p!=NULL;
}
static void *fk_gfx_buffer(void){return buffer();}
static void *fk_gfx_double(void)
{
    uint8_t *p=buffer();if(!p)return NULL;
    FrankGfx *g=active;
    if(g->doubled)return p;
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
static void fk_gfx_vsync(void)
{
#ifdef MURM_EXT_HOST
    FrankGfx *g=active;
    if(g && visible==g && !g->doubled){g->busy=true;(void)publish(g,0);g->busy=false;}
#endif
    (void)wait_frame();
}
static unsigned fk_frame_count(void){return frank_video_frame_count;}
static void fk_gfx_pace(void)
{
#ifdef MURM_EXT_HOST
    frank_gfx_service();
#endif
    /* Local direct SRAM scanout needs no PSRAM row cache. */
}
static unsigned char *fk_gfx_mode(int w,int h)
{
    if(!w && !h){fk_gfx_close();return NULL;}
    return fk_gfx_open(w,h,8);
}
static void fk_gfx_palette(int index,unsigned rgb)
{
    if(buffer())frank_bios_gfx_palette((unsigned)index&255u,rgb&0xffffffu);
}
static unsigned fk_gfx_palette_get(int index)
{
    /* Store/return RGB555 precision, as upstream vid_gfx_palette_get().
       Reading the real DAC also reflects the default palette. */
    return buffer()?frank_bios_gfx_palette_get((unsigned)index&255u):0;
}
static bool inside(int64_t x,int64_t y){return x>=0 && x<FRANK_GFX_W && y>=0 && y<FRANK_GFX_H;}
static void pixel(uint8_t *p,int64_t x,int64_t y,int c){if(inside(x,y))p[(size_t)y*FRANK_GFX_W+(size_t)x]=(uint8_t)c;}
static void fk_gfx_pixel(int x,int y,int c){uint8_t *p=buffer();if(p)pixel(p,x,y,c);}
static int fk_gfx_get(int x,int y){uint8_t *p=buffer();return p && inside(x,y)?p[(size_t)y*FRANK_GFX_W+(size_t)x]:-1;}
static void fk_gfx_clear(int c){uint8_t *p=buffer();if(p)memset(p,c,FRANK_GFX_BYTES);}
static void hline(uint8_t *p,int64_t a,int64_t b,int64_t y,int c)
{
    if(y<0 || y>=FRANK_GFX_H)return;
    if(a>b){int64_t t=a;a=b;b=t;}
    if(a<0)a=0;
    if(b>=FRANK_GFX_W)b=FRANK_GFX_W-1;
    if(a<=b)memset(p+y*FRANK_GFX_W+a,c,(size_t)(b-a+1));
}
static void vline(uint8_t *p,int64_t x,int64_t a,int64_t b,int c)
{
    if(x<0 || x>=FRANK_GFX_W)return;
    if(a>b){int64_t t=a;a=b;b=t;}
    if(a<0)a=0;
    if(b>=FRANK_GFX_H)b=FRANK_GFX_H-1;
    for(;a<=b;++a)p[a*FRANK_GFX_W+x]=(uint8_t)c;
}
/* Clip first, then Bresenham. Use floating point only for off-screen ends
 * to avoid signed-overflow in the intersection of arbitrary int inputs. */
static unsigned outcode(double x,double y)
{return (x<0?1u:x>FRANK_GFX_W-1?2u:0u)|(y<0?4u:y>FRANK_GFX_H-1?8u:0u);}
static bool clipline(int *a,int *b,int *c,int *d)
{
    double x0=*a,y0=*b,x1=*c,y1=*d;
    for(unsigned i=0;i<8;++i){
        unsigned u=outcode(x0,y0),v=outcode(x1,y1);
        if(!(u|v)){*a=(int)x0;*b=(int)y0;*c=(int)x1;*d=(int)y1;return true;}
        if(u&v)return false;
        unsigned o=u?u:v;double x,y;
        if(o&4){y=0;x=x0+(x1-x0)*(y-y0)/(y1-y0);}
        else if(o&8){y=FRANK_GFX_H-1;x=x0+(x1-x0)*(y-y0)/(y1-y0);}
        else if(o&1){x=0;y=y0+(y1-y0)*(x-x0)/(x1-x0);}
        else{x=FRANK_GFX_W-1;y=y0+(y1-y0)*(x-x0)/(x1-x0);}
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
    if(end>FRANK_GFX_H)end=FRANK_GFX_H;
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
    if((int64_t)cx+r<0 || (int64_t)cy+r<0 || (int64_t)cx-r>=FRANK_GFX_W || (int64_t)cy-r>=FRANK_GFX_H)return;
    if(r>4096){
        /* Bound work for extreme radii; exact squared distance for the
           filled circle, one-pixel annulus for the outline. */
        uint64_t rr=(uint64_t)r*r,lo=rr-(unsigned)r,hi=rr+(unsigned)r;
        for(int y=0;y<FRANK_GFX_H;++y)for(int x=0;x<FRANK_GFX_W;++x){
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
    uint8_t *p=buffer();if(!p || !src || w<=0 || h<=0 || pitch<w)return;
    if((uint64_t)(h-1)*(unsigned)pitch+(unsigned)w>SIZE_MAX)return;
    int64_t i0=x<0?-(int64_t)x:0,j0=y<0?-(int64_t)y:0,i1=w,j1=h;
    if((int64_t)x+i1>FRANK_GFX_W)i1=(int64_t)FRANK_GFX_W-x;
    if((int64_t)y+j1>FRANK_GFX_H)j1=(int64_t)FRANK_GFX_H-y;
    if(i0>=i1 || j0>=j1)return;
    for(int64_t j=j0;j<j1;++j){
        const uint8_t *s=(const uint8_t *)src+(size_t)j*(size_t)pitch+(size_t)i0;
        uint8_t *d=p+((int64_t)y+j)*FRANK_GFX_W+x+i0;
        size_t n=(size_t)(i1-i0);
        if(key<0)memmove(d,s,n);else for(size_t i=0;i<n;++i)if(s[i]!=key)d[i]=s[i];
    }
}
static int fk_gfx_text(int x,int y,const char *s,int fg,int bg)
{
    uint8_t *p=buffer();if(!p || !s)return 0;
    int n=0;uint32_t cp;
    while(*s && n<INT_MAX-8){
        cp=frank_text_next_utf8(&s);
        unsigned glyph=frank_text_glyph(cp,437);
        for(unsigned r=0;r<16;++r){
            uint8_t bits=font_8x16[glyph*16u+r];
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
/* Raster transforms use the same packed 8bpp source format as the screen.
 * Source and destination are separate images, as in the Frank API. The
 * caller owns the source storage (WARPH can select rows beyond screen height). */
static bool raster_source(const void *src,int w,int h,int pitch)
{
    return src && w>0 && h>0 && pitch>=w &&
           (uint64_t)(h-1)*(unsigned)pitch+(unsigned)w<=SIZE_MAX;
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
    if(!p || !src || pitch<FRANK_GFX_W)return;
    for(int y=0;y<FRANK_GFX_H;++y){
        int r=sy?sy[y]:y;
        if(r<0 || (uint64_t)(unsigned)r*(unsigned)pitch+FRANK_GFX_W>SIZE_MAX)continue;
        unsigned d=dx?wrap_coord(dx[y],FRANK_GFX_W):0;
        const uint8_t *s=(const uint8_t *)src+(size_t)r*(size_t)pitch;
        uint8_t *out=p+y*FRANK_GFX_W;
        unsigned n=FRANK_GFX_W-d;
        if(key<0 || key>255){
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
    if(!p || !dy || !raster_source(src,FRANK_GFX_W,FRANK_GFX_H,pitch))return;
    /* Normalize each column once. This avoids division per pixel. */
    uint16_t row[FRANK_GFX_W];
    for(unsigned x=0;x<FRANK_GFX_W;++x)row[x]=(uint16_t)wrap_coord(-(int64_t)dy[x],FRANK_GFX_H);
    for(unsigned y=0;y<FRANK_GFX_H;++y){
        uint8_t *out=p+y*FRANK_GFX_W;
        for(unsigned x=0;x<FRANK_GFX_W;++x){
            unsigned c=((const uint8_t *)src)[(size_t)row[x]*(size_t)pitch+x];
            if((int)c!=key)out[x]=(uint8_t)c;
            if(++row[x]==FRANK_GFX_H)row[x]=0;
        }
    }
}
/* Arithmetic right shift gives floor for negative 16.16 values on GCC/ARM.
 * Keep the full intermediate in 64 bits: clipping x0=INT_MIN and arbitrary
 * signed coefficients must not overflow, unlike a 32-bit accumulation. */
static void raster_span(uint8_t *p,int y,int x0,int x1,const uint8_t *src,int sw,int sh,int pitch,
                        int64_t u,int64_t v,int du,int dv,int key,int wrap)
{
    if(y<0 || y>=FRANK_GFX_H || x0>=x1 || x1<=0 || x0>=FRANK_GFX_W)return;
    if(x0<0){u+=(int64_t)du*-(int64_t)x0;v+=(int64_t)dv*-(int64_t)x0;x0=0;}
    if(x1>FRANK_GFX_W)x1=FRANK_GFX_W;
    uint8_t *out=p+y*FRANK_GFX_W;
    for(int x=x0;x<x1;++x,u+=du,v+=dv){
        int64_t sx=u>>16,sy=v>>16;
        if(wrap){sx=wrap_coord(sx,(unsigned)sw);sy=wrap_coord(sy,(unsigned)sh);}
        else if((uint64_t)sx>=(unsigned)sw || (uint64_t)sy>=(unsigned)sh)continue;
        unsigned c=src[(size_t)sy*(size_t)pitch+(size_t)sx];
        if((int)c!=key)out[x]=(uint8_t)c;
    }
}
static void fk_gfx_affine(const void *src,int sw,int sh,int pitch,const int *m,int key,int wrap)
{
    uint8_t *p=buffer();
    if(!p || !m || !raster_source(src,sw,sh,pitch))return;
    for(int y=0;y<FRANK_GFX_H;++y)
        raster_span(p,y,0,FRANK_GFX_W,src,sw,sh,pitch,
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
    if((int64_t)y0+last>FRANK_GFX_H)last=(int64_t)FRANK_GFX_H-y0;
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
#ifdef MURM_EXT_HOST
void frank_gfx_service(void){}
#endif
#endif
