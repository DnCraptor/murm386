/* Frank text ABI, following frank-dev fk.h, src/term/term.c and src/api/prog.c
 * (Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>).
 * Use the existing PC text screen; do not allocate a second framebuffer. */
#include <pico.h>
#include "frank_text.h"
#include "frank_gfx.h"
#if defined(PICO_RP2350) && PICO_RP2350
#include <limits.h>
#include <string.h>
extern uint32_t arm_elf_yield(void);
extern bool terminate_requested(void);

typedef struct {
    uint32_t value, min;
    uint8_t left;
} Utf8;
typedef struct {
    Utf8 utf;
    uint8_t esc, npar;
    uint16_t par[8];
} Decoder;
typedef struct {
    FrankTextSurface surface;
    int wx, wy, ww, wh, cx, cy;
    unsigned cp;
    uint8_t attr;
    bool ready, shape_saved;
    uint16_t old_shape;
    uint32_t colors[16];
    unsigned ncolors;
    Decoder dec[2];
} FrankText;
static FrankText *active;

/* Tables are the DOS OEM character sets, not the firmware's private Unicode
 * glyph numbering. The current VGA font must match the selected code page. */
static const uint16_t cp437[128] = {
    0x00c7, 0x00fc, 0x00e9, 0x00e2, 0x00e4, 0x00e0, 0x00e5, 0x00e7,
    0x00ea, 0x00eb, 0x00e8, 0x00ef, 0x00ee, 0x00ec, 0x00c4, 0x00c5,
    0x00c9, 0x00e6, 0x00c6, 0x00f4, 0x00f6, 0x00f2, 0x00fb, 0x00f9,
    0x00ff, 0x00d6, 0x00dc, 0x00a2, 0x00a3, 0x00a5, 0x20a7, 0x0192,
    0x00e1, 0x00ed, 0x00f3, 0x00fa, 0x00f1, 0x00d1, 0x00aa, 0x00ba,
    0x00bf, 0x2310, 0x00ac, 0x00bd, 0x00bc, 0x00a1, 0x00ab, 0x00bb,
    0x2591, 0x2592, 0x2593, 0x2502, 0x2524, 0x2561, 0x2562, 0x2556,
    0x2555, 0x2563, 0x2551, 0x2557, 0x255d, 0x255c, 0x255b, 0x2510,
    0x2514, 0x2534, 0x252c, 0x251c, 0x2500, 0x253c, 0x255e, 0x255f,
    0x255a, 0x2554, 0x2569, 0x2566, 0x2560, 0x2550, 0x256c, 0x2567,
    0x2568, 0x2564, 0x2565, 0x2559, 0x2558, 0x2552, 0x2553, 0x256b,
    0x256a, 0x2518, 0x250c, 0x2588, 0x2584, 0x258c, 0x2590, 0x2580,
    0x03b1, 0x00df, 0x0393, 0x03c0, 0x03a3, 0x03c3, 0x00b5, 0x03c4,
    0x03a6, 0x0398, 0x03a9, 0x03b4, 0x221e, 0x03c6, 0x03b5, 0x2229,
    0x2261, 0x00b1, 0x2265, 0x2264, 0x2320, 0x2321, 0x00f7, 0x2248,
    0x00b0, 0x2219, 0x00b7, 0x221a, 0x207f, 0x00b2, 0x25a0, 0x00a0,
};
static const uint16_t cp866[128] = {
    0x0410, 0x0411, 0x0412, 0x0413, 0x0414, 0x0415, 0x0416, 0x0417,
    0x0418, 0x0419, 0x041a, 0x041b, 0x041c, 0x041d, 0x041e, 0x041f,
    0x0420, 0x0421, 0x0422, 0x0423, 0x0424, 0x0425, 0x0426, 0x0427,
    0x0428, 0x0429, 0x042a, 0x042b, 0x042c, 0x042d, 0x042e, 0x042f,
    0x0430, 0x0431, 0x0432, 0x0433, 0x0434, 0x0435, 0x0436, 0x0437,
    0x0438, 0x0439, 0x043a, 0x043b, 0x043c, 0x043d, 0x043e, 0x043f,
    0x2591, 0x2592, 0x2593, 0x2502, 0x2524, 0x2561, 0x2562, 0x2556,
    0x2555, 0x2563, 0x2551, 0x2557, 0x255d, 0x255c, 0x255b, 0x2510,
    0x2514, 0x2534, 0x252c, 0x251c, 0x2500, 0x253c, 0x255e, 0x255f,
    0x255a, 0x2554, 0x2569, 0x2566, 0x2560, 0x2550, 0x256c, 0x2567,
    0x2568, 0x2564, 0x2565, 0x2559, 0x2558, 0x2552, 0x2553, 0x256b,
    0x256a, 0x2518, 0x250c, 0x2588, 0x2584, 0x258c, 0x2590, 0x2580,
    0x0440, 0x0441, 0x0442, 0x0443, 0x0444, 0x0445, 0x0446, 0x0447,
    0x0448, 0x0449, 0x044a, 0x044b, 0x044c, 0x044d, 0x044e, 0x044f,
    0x0401, 0x0451, 0x0404, 0x0454, 0x0407, 0x0457, 0x040e, 0x045e,
    0x00b0, 0x2219, 0x00b7, 0x221a, 0x2116, 0x00a4, 0x25a0, 0x00a0,
};
uint8_t frank_text_glyph(unsigned cp, unsigned codepage)
{
    static const uint16_t low[32]={0,0x263a,0x263b,0x2665,0x2666,0x2663,0x2660,0x2022,
        0x25d8,0x25cb,0x25d9,0x2642,0x2640,0x266a,0x266b,0x263c,0x25ba,0x25c4,
        0x2195,0x203c,0x00b6,0x00a7,0x25ac,0x21a8,0x2191,0x2193,0x2192,0x2190,
        0x221f,0x2194,0x25b2,0x25bc};
    if(cp<128)return (uint8_t)cp;
    if(cp==0x2302)return 127;
    for(unsigned i=1;i<32;++i)if(low[i]==cp)return (uint8_t)i;
    const uint16_t *table=codepage==866?cp866:cp437;
    for(unsigned i=0;i<128;++i)if(table[i]==cp)return (uint8_t)(i+128);
    return '?';
}
/* 0: incomplete, 1: code point, 2: replacement + retry this byte. */
static int utf_feed(Utf8 *u,uint8_t b,uint32_t *cp)
{
    if(u->left) {
        if((b&0xc0)!=0x80){u->left=0;*cp=0xfffd;return 2;}
        u->value=(u->value<<6)|(b&63u);
        if(--u->left)return 0;
        uint32_t c=u->value;
        *cp=c<u->min || c>0x10ffff || (c>=0xd800 && c<=0xdfff)?0xfffd:c;
        return 1;
    }
    if(b<0x80){*cp=b;return 1;}
    if(b>=0xc2 && b<=0xdf){u->left=1;u->value=b&31u;u->min=0x80;return 0;}
    if(b>=0xe0 && b<=0xef){u->left=2;u->value=b&15u;u->min=0x800;return 0;}
    if(b>=0xf0 && b<=0xf4){u->left=3;u->value=b&7u;u->min=0x10000;return 0;}
    *cp=0xfffd;return 1;
}
/* A malformed continuation byte is not consumed; the next call retries
 * it, just as the console's incremental decoder does. */
uint32_t frank_text_next_utf8(const char **s)
{
    Utf8 u={0};uint32_t cp;
    while(**s){
        int r=utf_feed(&u,(uint8_t)**s,&cp);
        if(r!=2)++*s;
        if(r)return cp;
    }
    return u.left?0xfffdu:0;
}
static int clamp(int v,int n){return v<0?0:v>=n?n-1:v;}
/* Intersect using 64-bit arithmetic: callers may supply arbitrary ints. */
static bool clip(int *x,int *y,int *w,int *h,int cols,int rows)
{
    int64_t x0=*x,y0=*y,x1=x0+*w,y1=y0+*h;
    if(x0<0)x0=0;
    if(y0<0)y0=0;
    if(x1>cols)x1=cols;
    if(y1>rows)y1=rows;
    if(x1<=x0 || y1<=y0)return false;
    *x=(int)x0;*y=(int)y0;*w=(int)(x1-x0);*h=(int)(y1-y0);return true;
}
static bool same_surface(const FrankTextSurface *a,const FrankTextSurface *b)
{
    return a->mode==b->mode && a->page==b->page && a->base==b->base &&
           a->cols==b->cols && a->rows==b->rows;
}
static bool refresh(void)
{
    FrankText *t=active;
    FrankTextSurface s;
    if(!t || !frank_bios_text_surface(&s))return false;
    if(!t->ready || !same_surface(&s,&t->surface)) {
        t->wx=t->wy=0;t->ww=(int)s.cols;t->wh=(int)s.rows;
        if(t->ready && t->surface.mode!=s.mode) {t->shape_saved=false;t->ncolors=0;}
        t->ready=true;
    }
    t->surface=s;
    t->cx=clamp((int)s.x-t->wx,t->ww);t->cy=clamp((int)s.y-t->wy,t->wh);
    t->cp=frank_fd_text_codepage();
    return true;
}
static void sync_cursor(void)
{
    FrankText *t=active;
    frank_bios_text_cursor(&t->surface,t->wx+t->cx,t->wy+t->cy);
    frank_fd_text_column((unsigned)(t->wx+t->cx));
}
static void fill(int x,int y,int w,int h,uint32_t cp,uint8_t attr)
{
    FrankText *t=active;
    if(!clip(&x,&y,&w,&h,(int)t->surface.cols,(int)t->surface.rows))return;
    uint8_t ch=frank_text_glyph(cp,t->cp);
    for(int j=0;j<h;++j)frank_bios_text_span(&t->surface,x,y+j,w,ch,attr);
}
static void fk_text_put(int x,int y,unsigned cp,int attr)
{
    if(refresh())fill(x,y,1,1,cp,(uint8_t)attr);
}
static void direct_cp(int x,int y,int n,uint32_t cp,uint8_t attr)
{
    int64_t col=(int64_t)x+n;
    if(col>=0 && col<(int)active->surface.cols)fill((int)col,y,1,1,cp,attr);
}
static int fk_text_puts(int x,int y,const char *s,int attr)
{
    if(!s || !refresh())return 0;
    Utf8 u={0};int n=0;uint32_t cp;
    for(;*s && n<(1<<20);++s) {
        int r=utf_feed(&u,(uint8_t)*s,&cp);
        if(r){direct_cp(x,y,n++,cp,(uint8_t)attr);if(r==2 && n<(1<<20) && utf_feed(&u,(uint8_t)*s,&cp))direct_cp(x,y,n++,cp,(uint8_t)attr);}
    }
    if(u.left && n<(1<<20))direct_cp(x,y,n++,0xfffd,(uint8_t)attr);
    return n;
}
static void fk_text_fill(int x,int y,int w,int h,unsigned cp,int attr)
{if(refresh())fill(x,y,w,h,cp,(uint8_t)attr);}
static int fk_text_cols(void){return refresh()?(int)active->surface.cols:0;}
static int fk_text_rows(void){return refresh()?(int)active->surface.rows:0;}
static void fk_text_attr(int attr){if(active)active->attr=(uint8_t)attr;}
static void window(int x,int y,int w,int h)
{
    FrankText *t=active;
    if(w<=0 || h<=0 || !clip(&x,&y,&w,&h,(int)t->surface.cols,(int)t->surface.rows)) {
        x=y=0;w=(int)t->surface.cols;h=(int)t->surface.rows;
    }
    t->wx=x;t->wy=y;t->ww=w;t->wh=h;t->cx=t->cy=0;
}
static void fk_text_window(int x,int y,int w,int h){if(refresh()){window(x,y,w,h);sync_cursor();}}
static void move(int x,int y){active->cx=clamp(x,active->ww);active->cy=clamp(y,active->wh);}
static void fk_text_goto(int x,int y){if(refresh()){window(0,0,0,0);move(x,y);sync_cursor();}}
static void fk_text_at(int x,int y){if(refresh()){move(x,y);sync_cursor();}}
static void fk_text_where(int *x,int *y){bool ok=refresh();if(x)*x=ok?active->cx:0;if(y)*y=ok?active->cy:0;}
static void clear_window(void){FrankText *t=active;fill(t->wx,t->wy,t->ww,t->wh,' ',t->attr);t->cx=t->cy=0;}
static void fk_text_clear(int attr){if(refresh()){window(0,0,0,0);active->attr=(uint8_t)attr;clear_window();sync_cursor();}}
static void fk_text_cursor(int on)
{
    if(!refresh())return;
    FrankText *t=active;
    if(!t->shape_saved){t->shape_saved=true;t->old_shape=t->surface.shape;}
    uint16_t shape=t->surface.shape;
    frank_bios_text_shape(on?(shape&~0x2000u):(shape|0x2000u));
}
static void fk_color(int index,unsigned rgb)
{
    if((unsigned)index>=16 || !refresh())return;
    FrankText *t=active;uint32_t saved;
    if(!frank_bios_text_color((unsigned)index,rgb,&saved))return;
    for(unsigned i=0;i<t->ncolors;++i)if((t->colors[i]>>24)==(saved>>24))return;
    if(t->ncolors<16)t->colors[t->ncolors++]=saved;
}
static void newline(void)
{
    FrankText *t=active;t->cx=0;
    if(++t->cy>=t->wh){t->cy=t->wh-1;frank_bios_text_scroll(&t->surface,t->wx,t->wy,t->ww,t->wh,t->attr);}
}
static void term_cp(uint32_t cp)
{
    FrankText *t=active;
    switch(cp) {
    case '\n':newline();break;
    case '\r':t->cx=0;break;
    case '\b':if(t->cx>0)--t->cx;break;
    case '\t':do term_cp(' ');while(t->cx&7);break;
    default:
        if(cp>=32){fill(t->wx+t->cx,t->wy+t->cy,1,1,cp,t->attr);if(++t->cx>=t->ww)newline();}
    }
}
static void erase_line(int how)
{
    FrankText *t=active;int x=how==0?t->cx:0,end=how==1?t->cx+1:t->ww;
    if(how>=0 && how<=2)fill(t->wx+x,t->wy+t->cy,end-x,1,' ',t->attr);
}
/* Same basic CSI subset as Frank's console. Bounded numeric parsing avoids
 * overflow and only affects the actual terminal, never redirected files. */
static void csi(Decoder *d,uint8_t final)
{
    FrankText *t=active;int n=d->npar&&d->par[0]?d->par[0]:1;
    int p=d->npar?d->par[0]:0;
    switch(final) {
    case 'm': {
        static const uint8_t pc_order[]={0,4,2,6,1,5,3,7};
        unsigned a=t->attr;
        for(unsigned i=0;i<(d->npar?d->npar:1u);++i){
            unsigned v=d->npar?d->par[i]:0;
            if(!v)a=7;else if(v==1)a|=8;else if(v==22)a&=~8u;
            else if(v==7)a=((a&15)<<4)|(a>>4);
            else if(v>=30&&v<=37)a=(a&0xf8)|pc_order[v-30];
            else if(v==39)a=(a&0xf8)|7;
            else if(v>=40&&v<=47)a=(a&15)|(pc_order[v-40]<<4);
            else if(v==49)a&=15;
            else if(v>=90&&v<=97)a=(a&0xf0)|8|pc_order[v-90];
            else if(v>=100&&v<=107)a=(a&15)|((8|pc_order[v-100])<<4);
        }
        t->attr=(uint8_t)a;break;
    }
    case 'H':case 'f':move((d->npar>1&&d->par[1]?d->par[1]:1)-1,n-1);break;
    case 'A':move(t->cx,t->cy-n);break;
    case 'B':move(t->cx,t->cy+n);break;
    case 'C':move(t->cx+n,t->cy);break;
    case 'D':move(t->cx-n,t->cy);break;
    case 'G':move(n-1,t->cy);break;
    case 'K':erase_line(p);break;
    case 'J':if(p==2)clear_window();else if(!p){erase_line(0);fill(t->wx,t->wy+t->cy+1,t->ww,t->wh-t->cy-1,' ',t->attr);}break;
    default:break;
    }
}
static void console_byte(Decoder *d,uint8_t b)
{
    if(d->esc==1){d->esc=b=='['?2:0;d->npar=0;memset(d->par,0,sizeof d->par);return;}
    if(d->esc==2){
        if(b>='0'&&b<='9'){
            if(!d->npar)d->npar=1;
            unsigned v=d->par[d->npar-1]*10u+b-'0';d->par[d->npar-1]=(uint16_t)(v>32767?32767:v);
        }else if(b==';'){if(!d->npar)d->npar=1;if(d->npar<8)++d->npar;}
        else if(b!='?'){d->esc=0;if(b>=0x40&&b<=0x7e)csi(d,b);}
        return;
    }
    uint32_t cp;int r=utf_feed(&d->utf,b,&cp);
    if(!r)return;
    if(r==2){term_cp(cp);console_byte(d,b);return;}
    if(cp==27)d->esc=1;else term_cp(cp);
}
long frank_text_console_write(int handle,const unsigned char *src,size_t n)
{
    if(!active || (handle!=1 && handle!=2) || !frank_fd_is_console(handle))return -1;
    /* Do not send DOS teletype writes to a graphics aperture. The 4a
       backend borrows VRAM and restores the original text contents;
       stdout/stderr redirected to files still follow the FDOS path. */
    if(frank_gfx_active()) {
        size_t done=0;
        while(done<n && !terminate_requested()) {
            (void)arm_elf_yield();
            if(!terminate_requested())frank_fd_text_service(handle);
            if(terminate_requested())break;
            done+=n-done>128?128:n-done;
        }
        return (long)done;
    }
    if(!refresh())return -1;
    size_t done=0;Decoder *d=&active->dec[handle-1];
    while(done<n && !terminate_requested()) {
        size_t end=n-done>128?done+128:n;
        for(;done<end;++done)console_byte(d,src[done]);
        sync_cursor();
        (void)arm_elf_yield();
        if(!terminate_requested())frank_fd_text_service(handle);
        /* Menus/TSRs may change the BIOS cursor or mode during service. */
        if(done<n && !refresh())break;
    }
    return (long)done;
}
int frank_text_run(int (*body)(void *),void *opaque)
{
    FrankText t={.attr=7};FrankText *saved=active;active=&t;
    int rc=body(opaque);
    FrankTextSurface s;
    if(t.ready && frank_bios_text_surface(&s) && s.mode==t.surface.mode){
        if(!terminate_requested() && refresh()){
            for(unsigned i=0;i<2;++i)if(t.dec[i].utf.left)term_cp(0xfffd);
            sync_cursor();
        }
        while(t.ncolors)frank_bios_text_restore_color(t.colors[--t.ncolors]);
        if(t.shape_saved)frank_bios_text_shape(t.old_shape);
    }
    active=saved;return rc;
}
#define X(f) {#f,(void *)(f)}
static const struct { const char *name; void *addr; } exports[]={
    X(fk_text_cols),X(fk_text_rows),X(fk_text_put),X(fk_text_puts),X(fk_text_fill),
    X(fk_text_attr),X(fk_text_goto),X(fk_text_where),X(fk_text_window),X(fk_text_at),
    X(fk_text_clear),X(fk_text_cursor),X(fk_color),
};
#undef X
uintptr_t frank_text_lookup(const char *name)
{
    if(name)for(size_t i=0;i<sizeof exports/sizeof exports[0];++i)
        if(!strcmp(name,exports[i].name))return (uintptr_t)exports[i].addr;
    return 0;
}
#else
uintptr_t frank_text_lookup(const char *name){(void)name;return 0;}
int frank_text_run(int (*body)(void *),void *opaque){return body(opaque);}
long frank_text_console_write(int handle,const unsigned char *src,size_t n){(void)handle;(void)src;(void)n;return -1;}
#endif
