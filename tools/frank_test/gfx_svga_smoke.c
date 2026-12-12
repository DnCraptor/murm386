/* Frank SVGA packed indexed mode smoke test (1/2/4bpp, MSB-first). */
extern int printf(const char *,...);
extern int puts(const char *);
extern void *fk_gfx_open(int,int,int),*fk_gfx_double(void),*fk_gfx_flip(void);
extern void fk_gfx_close(void),fk_gfx_clear(int),fk_gfx_pixel(int,int,int),fk_gfx_palette(int,unsigned);
extern void fk_gfx_fill(int,int,int,int,int),fk_gfx_rect(int,int,int,int,int),fk_gfx_line(int,int,int,int,int);
extern void fk_gfx_circle(int,int,int,int),fk_gfx_vsync(void),fk_sleep_ms(unsigned);
extern int fk_gfx_get(int,int),fk_gfx_text(int,int,const char *,int,int);
extern void fk_gfx_affine(const void *,int,int,int,const int *,int,int);
typedef struct {void *fb;int w,h,bpp,pitch,psram,doubled;} Info;
extern int fk_gfx_info(Info *);
typedef struct {unsigned code;unsigned char mods,hid,pad[2];} Key;
extern int fk_key_wait(Key *);
static const unsigned colors[]={0x000000,0xffffff,0x00ffff,0xff0000,0xffff00,0x00ff00,0x0000ff,0xff00ff,
0x555555,0xaaaaaa,0x00aaaa,0xaa0000,0xaaaa00,0x00aa00,0x0000aa,0xaa00aa};
static int scene(int bpp){
    const char *title=bpp==1?"800x600x1":bpp==2?"800x600x2":"800x600x4";
    int n=1<<bpp, pitch=800*bpp/8;
    unsigned char *p=fk_gfx_open(800,600,bpp);Info i;
    if(!p)return 1;
    if(!fk_gfx_info(&i)||i.fb!=p||i.w!=800||i.h!=600||i.bpp!=bpp||i.pitch!=pitch||!i.psram||i.doubled||fk_gfx_double())return 2;
    for(int c=0;c<n;++c)fk_gfx_palette(c,colors[c]);
    fk_gfx_clear(0);fk_gfx_rect(0,0,800,600,1);
    fk_gfx_text(20,20,title,1,0);fk_gfx_text(20,42,"Direct packed writes / MSB first",1,0);
    /* Pixel group 10010010 in raw storage, asymmetric at each depth. */
    for(int y=65;y<105;++y)for(int x=0;x<pitch;++x)p[y*pitch+x]=0x92;
    for(int k=0;k<8/bpp;++k)if(fk_gfx_get(k,65)!=((0x92>>(8-bpp*(k+1)))&(n-1)))return 3;
    for(int c=0;c<n;++c)fk_gfx_fill(20+c*(760/n),125,760/n,80,c);
    fk_gfx_line(20,220,779,399,1);fk_gfx_line(20,399,779,220,1);
    fk_gfx_circle(400,309,70,1);
    /* Source tile in the ABI's packed format; identity affine placed at 20,420. */
    const unsigned char tile[4]={0x92,0x69,0x92,0x69};
    int m[6]={65536,0,-20*65536,0,65536,-420*65536};
    fk_gfx_affine(tile,8/bpp,4,1,m,-1,0);
    fk_gfx_text(20,570,"Press any key",1,0);
    if(fk_gfx_flip()!=p)return 4;
    Key k;fk_key_wait(&k);
    fk_gfx_close();return 0;
}
int main(int argc,char **argv){
    (void)argc;(void)argv;
    puts("Frank SVGA packed modes: original text screen must be restored");
    for(int bpp=1;bpp<=4;bpp*=2){int rc=scene(bpp);if(rc){fk_gfx_close();printf("Frank SVGA packed %d bpp failed: %d\n",bpp,rc);return rc;}}
    puts("Frank SVGA packed gfx OK");return 42;
}
