/* Frank ABI EXT HOST 320x240x8 smoke test; also works locally with 'l'. */
extern int printf(const char *,...),puts(const char *);
extern void *fk_gfx_open(int,int,int),*fk_gfx_double(void),*fk_gfx_flip(void);
extern void fk_gfx_close(void),fk_gfx_clear(int),fk_gfx_palette(int,unsigned),fk_gfx_vsync(void);
extern void fk_gfx_fill(int,int,int,int,int),fk_gfx_rect(int,int,int,int,int);
extern int fk_gfx_text(int,int,const char *,int,int);
extern unsigned fk_gfx_palette_get(int);
extern unsigned long long fk_time_us(void);
extern void fk_sleep_ms(unsigned);
typedef struct {void *fb;int w,h,bpp,pitch,psram,doubled;} Info;
extern int fk_gfx_info(Info *);
typedef struct {unsigned code;unsigned char mods,hid,pad[2];} Key;
extern void fk_key_wait(Key *);
static void scene(unsigned char *fb,int second){
    for(int y=0;y<240;++y)for(int x=0;x<320;++x)fb[y*320+x]=(unsigned char)(16+(x/16)+(y/16)*20u+second*17u);
    fk_gfx_fill(12,12,296,216,0);fk_gfx_rect(12,12,296,216,15);
    fk_gfx_text(24,24,second?"Page 1 - after flip":"Page 0 - direct writes",15,0);
    fk_gfx_text(24,48,"320x240x8 Frank",14,0);
    fk_gfx_text(24,202,"Press any key",15,0);
}
static int fail(const char *s){fk_gfx_close();puts(s);return 1;}
int main(int argc,char **argv){
    int local=argc>1 && argv[1][0]=='l',implicit=argc>1 && argv[1][0]=='a';
    puts("Frank EXT gfx - original screen must return");
    Info i;unsigned char *a=fk_gfx_open(320,240,8);
    if(!a)return fail("320x240x8 unavailable");
    if(!fk_gfx_info(&i) || i.fb!=a || i.w!=320 || i.h!=240 || i.pitch!=320 || i.bpp!=8 || i.psram==local)return fail("info FAIL");
    int psram=i.psram;
    for(int c=16;c<256;++c)fk_gfx_palette(c,((unsigned)c<<16)|((unsigned)(255-c)<<8)|((unsigned)c^85u));
    fk_gfx_palette(15,0xffffff);if(fk_gfx_palette_get(15)!=0xffffff)return fail("palette FAIL");
    scene(a,0);
    /* No explicit flip/vsync: direct stores must become visible by service. */
    fk_sleep_ms(300);Key k;fk_key_wait(&k);
    /* Sparse updates to 8 consecutive rows. */
    for(int y=100;y<108;++y)for(int x=32;x<288;++x)a[y*320+x]=15;
    fk_gfx_text(24,72,"White bar - auto publish",15,0);fk_key_wait(&k);
    unsigned char *b=fk_gfx_double();if(!b || b==a)return fail("double FAIL");
    if(!fk_gfx_info(&i) || !i.doubled || i.fb!=b)return fail("double info FAIL");
    scene(b,1);fk_gfx_text(24,72,"Hidden for one second",15,0);
    fk_sleep_ms(1000); /* Page 0 must remain displayed. */
    unsigned long t=(unsigned long)fk_time_us();
    if(fk_gfx_flip()!=a)return fail("flip FAIL");
    unsigned long full=(unsigned long)fk_time_us()-t;
    fk_key_wait(&k);
    /* A single changed row on the old page; this is a sparse flip. */
    for(int x=32;x<288;++x)a[130*320+x]=14;
    t=(unsigned long)fk_time_us();if(fk_gfx_flip()!=b)return fail("flip back FAIL");
    unsigned long sparse=(unsigned long)fk_time_us()-t;fk_key_wait(&k);
    if(implicit)return 42;
    fk_gfx_close();printf("Frank EXT gfx OK (psram=%d, full=%lu us, sparse=%lu us)\n",psram,full,sparse);
    return 42;
}
