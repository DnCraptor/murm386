/* All Frank graphics geometries; single test for local and EXT firmware. */
extern int printf(const char *,...);
extern int puts(const char *);
extern void *fk_gfx_open(int,int,int), *fk_gfx_flip(void), *fk_gfx_double(void);
extern void fk_gfx_close(void), fk_gfx_clear(int), fk_gfx_pixel(int,int,int);
extern void fk_gfx_palette(int,unsigned), fk_gfx_fill(int,int,int,int,int);
extern void fk_gfx_rect(int,int,int,int,int), fk_gfx_line(int,int,int,int,int);
extern void fk_gfx_vsync(void), fk_gfx_pace(void);
extern int fk_gfx_get(int,int), fk_gfx_text(int,int,const char *,int,int);
extern void fk_gfx_blit(int,int,int,int,const void *,int,int);
extern void fk_gfx_affine(const void *,int,int,int,const int *,int,int);
typedef struct {void *fb;int w,h,bpp,pitch,psram,doubled;} Info;
typedef struct {unsigned code;unsigned char mods,hid,pad[2];} Key;
extern int fk_gfx_info(Info *), fk_key_wait(Key *);
static const struct {int w,h,bpp; const char *name;} modes[]={
    {320,240,8,"320x240x8"},{320,240,16,"320x240x16 BGR555"},
    {640,480,1,"640x480x1"},{640,480,2,"640x480x2"},{640,480,4,"640x480x4"},
    {640,480,8,"640x480x8"}, {800,600,1,"800x600x1"},{800,600,2,"800x600x2"},{800,600,4,"800x600x4"}
};
static int scene(unsigned n){
    int w=modes[n].w,h=modes[n].h,b=modes[n].bpp;
    unsigned char *p=fk_gfx_open(w,h,b);Info i;
    if(!p)return 0;
    if(!fk_gfx_info(&i)||i.fb!=p||i.w!=w||i.h!=h||i.bpp!=b||i.pitch!=w*b/8)return -1;
    const int max=b==16?0x7fff:(1<<b)-1;
    if(b!=16){
        for(int c=0;c<=max;++c){unsigned q=(unsigned)c*255u/(unsigned)max;fk_gfx_palette(c,q*0x010101u);}
        if(max>=3){fk_gfx_palette(1,0xff0000);fk_gfx_palette(2,0x00ff00);fk_gfx_palette(3,0x0000ff);}
    }
    fk_gfx_clear(0);fk_gfx_rect(0,0,w,h,max);
    fk_gfx_text(8,8,modes[n].name,max,0);
    if(b==16){
        fk_gfx_fill(8,30,96,24,31);fk_gfx_fill(112,30,96,24,31<<5);fk_gfx_fill(216,30,96,24,31<<10);
        for(int y=65;y<160;++y){
            fk_gfx_pace();
            for(int x=0;x<w;++x){unsigned c=(x*31u/(w-1))|((y-65)*31u/94u<<5)|((w-1-x)*31u/(w-1)<<10);
                p[y*i.pitch+2*x]=(unsigned char)c;p[y*i.pitch+2*x+1]=(unsigned char)(c>>8);}
        }
        static const unsigned short tile[]={31,0x3e0,0x7c00,0x7fff};
        fk_gfx_blit(5,170,4,1,tile,8,-1);
        if(fk_gfx_get(5,170)!=31||fk_gfx_get(8,170)!=0x7fff)return -2;
        const int m[]={65536,0,-20*65536,0,65536,-180*65536};
        fk_gfx_affine(tile,4,1,8,m,-1,0);
        if(fk_gfx_get(23,180)!=0x7fff)return -3;
    }else{
        for(int y=30;y<h-24;++y){
            fk_gfx_pace();
            for(int x=0;x<i.pitch;++x)p[y*i.pitch+x]=(unsigned char)(x*13+y*7);
        }
        fk_gfx_rect(0,0,w,h,max);
        if(w==640 && b==8){
            /* SRAM/cache transition at row 400, and bottom-right pixel. */
            fk_gfx_fill(0,398,w,2,1);fk_gfx_fill(0,400,w,2,2);
            fk_gfx_fill(0,402,w,2,3);fk_gfx_pixel(w-1,h-1,255);
            if(p[479*640+639]!=255)return -4;
        }
    }
    fk_gfx_line(0,h-20,w-1,h-20,max);
    fk_gfx_text(8,h-17,"Press any key",max,0);
    if(fk_gfx_flip()!=p)return -5;
    Key key;fk_key_wait(&key);fk_gfx_close();return 1;
}
int main(int argc,char **argv){
    (void)argc;(void)argv;
    unsigned ok=0,skipped=0;
    for(unsigned n=0;n<sizeof modes/sizeof modes[0];++n){
        int rc=scene(n);
        if(rc<0){fk_gfx_close();printf("FAIL %s: %d\n",modes[n].name,rc);return 1;}
        if(rc){++ok;printf("OK %s\n",modes[n].name);}else{++skipped;printf("SKIP %s (mode or memory unavailable)\n",modes[n].name);}
    }
    printf("Frank graphics: %u OK, %u unavailable\n",ok,skipped);
    return ok?42:1;
}
