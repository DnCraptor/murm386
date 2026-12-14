/* Standalone PicoMite APP video/mouse UAT. Space advances, Esc exits,
 * M recentres the mouse. No private CRT or libc. */
#include "../../src/compat/frank/pmapp_abi.h"
static void pixel(pmapp_video *v,unsigned x,unsigned y,unsigned c)
{
    if(x>=v->width||y>=v->height)return;
    uint8_t *p=v->fb+y*v->pitch;
    if(v->bpp==16){p[2*x]=(uint8_t)c;p[2*x+1]=(uint8_t)(c>>8);}
    else if(v->bpp==8)p[x]=(uint8_t)c;
    else if(v->bpp==4){unsigned k=(x&1u)*4u;p[x/2]=(uint8_t)((p[x/2]&~(15u<<k))|((c&15u)<<k));}
    else {unsigned k=x&7u;p[x/8]=(uint8_t)((p[x/8]&~(1u<<k))|((c&1u)<<k));}
}
static void invert(pmapp_video *v,int x,int y)
{
    if(x<0||y<0||(unsigned)x>=v->width||(unsigned)y>=v->height)return;
    uint8_t *p=v->fb+(unsigned)y*v->pitch;
    if(v->bpp==16){p[2*x]^=255;p[2*x+1]^=127;}
    else if(v->bpp==8)p[x]^=255;
    else if(v->bpp==4)p[x/2]^=(uint8_t)(15u<<((x&1u)*4u));
    else p[x/8]^=(uint8_t)(1u<<(x&7u));
}
static void cross(pmapp_video *v,int x,int y)
{
    for(int i=-7;i<=7;++i){invert(v,x+i,y);if(i)invert(v,x,y+i);}
}
__attribute__((section(".text.entry")))
int app_start(pmapp_start *s)
{
    const struct pmapp_services *v=s->svc;
    v->con_puts("APP video/mouse: MODE 1..5. Space=next, M=centre, ESC=exit.\r\n");
    for(int mode=1;mode<=5;++mode){
        int b=mode==1?1:mode<=3?4:mode==4?16:8;
        pmapp_video f;
        if(v->video_mode(mode,b,&f)!=0)return 10+mode;
        if(f.width!=(unsigned)((mode==1||mode==3)?640:320)||f.height!=(f.width==640?480u:240u)||
           f.bpp!=(unsigned)b||f.copies!=1||f.pitch!=f.width*f.bpp/8||!f.fb)return 20+mode;
        for(unsigned y=0;y<f.height;++y)for(unsigned x=0;x<f.width;++x){
            unsigned band=x*8/f.width,c;
            if(b==1)c=(x/3+y/5)&1;
            else if(b==4)c=(band*2+(y>=f.height/2))&15;
            else if(b==8)c=band*32+(y>=f.height/2?31:0);
            else c=(band&4u?0x7c00u:0u)|(band&2u?0x03e0u:0u)|(band&1u?0x001fu:0u);
            if(y<12)c=x&((1u<<b)-1u); /* asymmetric packed-pixel stripe */
            pixel(&f,x,y,c);
        }
        if(b==4){uint8_t rgb[3]={255,128,0};if(v->video_palette(1,1,rgb)!=0)return 30+mode;}
        v->mouse_set((int)f.width/2,(int)f.height/2);
        int ox=-1,oy=-1;
        for(;;){
            if(v->poll())return 43;
            int k=v->con_getc();if(k==27)return 42;if(k==' ')break;
            if(k=='m'||k=='M')v->mouse_set((int)f.width/2,(int)f.height/2);
            int m[4];
            if(v->mouse(m)&&(m[0]!=ox||m[1]!=oy)){
                if(ox>=0)cross(&f,ox,oy);
                ox=m[0];oy=m[1];cross(&f,ox,oy);
            }
            v->video_wait();
        }
    }
    return 42;
}
