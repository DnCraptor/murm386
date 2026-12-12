/* Frank ABI raster effects smoke test: 320x240x8. */
extern int puts(const char *);
extern void *fk_gfx_open(int,int,int);
extern void fk_gfx_close(void),fk_gfx_clear(int),fk_gfx_palette(int,unsigned);
extern int fk_gfx_get(int,int),fk_gfx_text(int,int,const char *,int,int);
extern void fk_gfx_warp_h(const void *,int,const short *,const short *,int);
extern void fk_gfx_warp_v(const void *,int,const short *,int);
extern void fk_gfx_affine(const void *,int,int,int,const int *,int,int);
extern void fk_gfx_rotozoom(const void *,int,int,int,int,int,int,int,int,int,int,int);
extern void fk_gfx_span(const void *,int,int,int,int,int,const int *,int,int);
typedef struct { unsigned code; unsigned char mods,hid,pad[2]; } Key;
extern void fk_key_wait(Key *);
static unsigned char src[320*240];
static short dx[240],sy[240],dy[320];
static int rows[240][6];
static int wave(int x){int q=x&63;return q<32?q-16:47-q;}
static void pause(const char *caption){Key k;fk_gfx_text(8,8,caption,15,0);fk_gfx_text(8,216,"Press any key",15,0);fk_key_wait(&k);}
static int fail(const char *msg){fk_gfx_close();puts(msg);return 1;}
int main(void){
    if(!fk_gfx_open(320,240,8)){puts("320x240x8 unavailable");return 1;}
    for(int c=16;c<256;++c)fk_gfx_palette(c,((unsigned)c<<16)|((unsigned)(255-c)<<8)|((unsigned)c^85u));
    for(int y=0;y<240;++y)for(int x=0;x<320;++x){
        src[y*320+x]=(x%32<2 || y%32<2)?15:(unsigned char)(16+(x/32)*16+y/16);
    }
    for(int y=0;y<240;++y){dx[y]=(short)(2*wave(y));sy[y]=(short)y;}
    for(int x=0;x<320;++x)dy[x]=(short)(2*wave(x));
    fk_gfx_warp_h(src,320,dx,sy,-1);
    if(fk_gfx_get(0,0)!=src[288])return fail("WARPH FAIL");
    pause("WARPH - row waves");
    fk_gfx_warp_v(src,320,dy,-1);
    if(fk_gfx_get(0,0)!=src[32*320])return fail("WARPV FAIL");
    pause("WARPV - column waves");
    const int m[6]={65536,32768,-40*65536,0,65536,0};
    fk_gfx_clear(0);fk_gfx_affine(src,320,240,320,m,-1,1);
    if(fk_gfx_get(0,0)!=src[280])return fail("AFFINE FAIL");
    pause("AFFINE - shear + wrap");
    fk_gfx_clear(0);fk_gfx_rotozoom(src,320,240,320,160,120,90,1000,160,120,-1,0);
    if(fk_gfx_get(160,120)!=src[120*320+160] || fk_gfx_get(161,120)!=src[119*320+160])return fail("ROTOZOOM FAIL");
    pause("ROTOZOOM - 90 degrees");
    for(int y=0;y<240;++y){
        int w=y<120?y:239-y;
        rows[y][0]=160-w;rows[y][1]=160+w;
        rows[y][2]=(160-w)*65536;rows[y][3]=y*65536;
        rows[y][4]=65536;rows[y][5]=0;
    }
    fk_gfx_clear(0);fk_gfx_span(src,320,240,320,0,240,&rows[0][0],-1,0);
    if(fk_gfx_get(0,100)!=0 || fk_gfx_get(160,100)!=src[100*320+160])return fail("SPAN FAIL");
    pause("SPAN - diamond window");
    fk_gfx_close();puts("Frank raster OK");return 42;
}
