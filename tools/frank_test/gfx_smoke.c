/* Frank ABI 320x240 indexed graphics smoke test. */
extern int printf(const char *,...);
extern int puts(const char *);
extern void *fk_gfx_open(int,int,int),*fk_gfx_double(void),*fk_gfx_flip(void),*fk_gfx_buffer(void);
extern void fk_gfx_close(void),fk_gfx_clear(int),fk_gfx_pixel(int,int,int),fk_gfx_palette(int,unsigned);
extern void fk_gfx_fill(int,int,int,int,int),fk_gfx_rect(int,int,int,int,int),fk_gfx_line(int,int,int,int,int);
extern void fk_gfx_circle(int,int,int,int),fk_gfx_disc(int,int,int,int),fk_gfx_vsync(void);
extern int fk_gfx_get(int,int),fk_gfx_text(int,int,const char *,int,int);
extern unsigned fk_gfx_palette_get(int),fk_frame_count(void);
typedef struct { void *fb; int w,h,bpp,pitch,psram,doubled; } Info;
extern int fk_gfx_info(Info *);
typedef struct { unsigned code; unsigned char mods,hid,pad[2]; } Key;
extern void fk_key_wait(Key *);
static void scene(unsigned char *fb,int second){
    fk_gfx_clear(0);
    for(int y=0;y<240;++y)for(int x=0;x<320;++x)fb[y*320+x]=(unsigned char)(16+(x/16)+(y/16)*20u);
    fk_gfx_fill(12,12,296,216,0);fk_gfx_rect(12,12,296,216,15);
    fk_gfx_line(-5,215,325,25,14);fk_gfx_line(-5,25,325,215,11);
    fk_gfx_disc(160,120,45,second?9:12);fk_gfx_circle(160,120,50,15);
    fk_gfx_text(28,25,second?"Page 1: double buffer":"Page 0: direct VRAM",15,0);
    fk_gfx_text(28,46,"frank-dev: Привет, Ελλάδα ½ ¼ ¾",14,0);
    fk_gfx_text(28,202,"Press any key",15,0);
}
int main(int argc,char **argv){
    puts("Frank gfx stage 4a - screen must return here");
    Info i;unsigned char *a=fk_gfx_open(320,240,8);
    if(!a){puts("320x240x8 unavailable");return 1;}
    if(!fk_gfx_info(&i) || i.fb!=a || i.w!=320 || i.h!=240 || i.pitch!=320 || i.bpp!=8 || i.psram){fk_gfx_close();return 2;}
    for(int c=16;c<256;++c)fk_gfx_palette(c,((unsigned)c<<16)|((unsigned)(255-c)<<8)|((unsigned)c^85u));
    fk_gfx_palette(15,0xffffff);if(fk_gfx_palette_get(15)!=0xffffff){fk_gfx_close();return 3;}
    scene(a,0);fk_gfx_pixel(160,120,7);if(fk_gfx_get(160,120)!=7 || fk_gfx_get(-1,0)!=-1){fk_gfx_close();return 4;}
    unsigned before=fk_frame_count();fk_gfx_vsync();if(fk_frame_count()==before){fk_gfx_close();return 5;}
    Key k;fk_key_wait(&k);
    unsigned char *b=fk_gfx_double();int doubled=b!=0;
    if(b){if(b==a || !fk_gfx_info(&i) || !i.doubled){fk_gfx_close();return 6;}scene(b,1);if(fk_gfx_flip()!=a){fk_gfx_close();return 7;}fk_key_wait(&k);}
    if(argc>1 && argv[1][0]=='a')return 42; /* implicit close */
    fk_gfx_close();printf("Frank gfx OK (double=%d)\n",doubled);return 42;
}
