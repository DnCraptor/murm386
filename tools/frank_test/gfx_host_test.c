/* Graphics ABI host tests. No hardware scanout or BIOS implementation. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include "../../src/compat/frank/unicode.c"
#include "../../src/compat/frank/gfx.c"
static uint8_t ram[256*1024+32], original[sizeof ram];
static const uint8_t *tail;
void frank_bios_gfx_set_tail(const uint8_t *p){tail=p;}
static unsigned pal[256], page, allocs, frees, fail_alloc, entered, left;
static size_t capacity=2*FRANK_GFX_BYTES;
static bool stopped, allow_enter=true, stuck;
static uint32_t now;
volatile uint32_t frank_video_frame_count;
/* Asymmetric row from the built-in F glyph: bits 1 and 2 on the left. */
const uint8_t font_8x16[4096]={['F'*16+5]=0x06};
uint32_t time_us_32(void){return now;}
uint32_t arm_elf_yield(void){now+=1000;if(!stuck)++frank_video_frame_count;return now;}
bool terminate_requested(void){return stopped;}
void *arm_native_app_malloc(size_t n){if(fail_alloc)return NULL;++allocs;return malloc(n);}
void *frank_gfx_psram_alloc(size_t n){return arm_native_app_malloc(n);}
void arm_native_app_free(void *p){++frees;free(p);}
uint8_t *frank_bios_gfx_buffer(size_t *n){*n=capacity;return ram+16;}
bool frank_bios_gfx_enter(FrankGfxVideo *s,int w,int h,int bpp){(void)s;(void)w;(void)h;(void)bpp;if(!allow_enter)return false;++entered;page=0;return true;}
void frank_bios_gfx_leave(const FrankGfxVideo *s){(void)s;++left;}
void frank_bios_gfx_page(unsigned n){assert(n<=1);page=n;}
void frank_bios_gfx_palette(unsigned i,unsigned c){assert(i<256);pal[i]=c;}
unsigned frank_bios_gfx_palette_get(unsigned i){return pal[i];}
static int nested(void *p){(void)p;assert(frank_gfx_active());assert(!fk_gfx_open(320,240,8));assert(!fk_gfx_info(NULL));fk_gfx_close();return 9;}
static void raster_test(void)
{
    static uint8_t src[242*324];
    short dx[240]={0},sy[240],dy[320]={0};
    for(unsigned y=0;y<242;++y)for(unsigned x=0;x<324;++x)
        src[y*324+x]=(uint8_t)(x+3*y);
    for(int y=0;y<240;++y)sy[y]=(short)y;
    dx[0]=-1;dx[1]=321;dx[2]=SHRT_MIN;sy[3]=-1;sy[4]=241;
    fk_gfx_clear(99);fk_gfx_warp_h(src,324,dx,sy,-1);
    assert(fk_gfx_get(0,0)==src[319] && fk_gfx_get(1,0)==src[0]);
    assert(fk_gfx_get(319,1)==src[324]);
    assert(fk_gfx_get(0,2)==src[648+wrap_coord(SHRT_MIN,320)]);
    assert(fk_gfx_get(0,3)==99 && fk_gfx_get(319,4)==src[241*324+319]);
    fk_gfx_clear(99);fk_gfx_warp_h(src,324,NULL,NULL,0);
    assert(fk_gfx_get(0,0)==99 && fk_gfx_get(1,0)==1);
    dy[0]=1;dy[1]=-1;dy[2]=SHRT_MIN;
    fk_gfx_clear(99);fk_gfx_warp_v(src,324,dy,-1);
    assert(fk_gfx_get(0,0)==src[239*324] && fk_gfx_get(0,1)==src[0]);
    assert(fk_gfx_get(1,239)==src[1] && fk_gfx_get(2,0)==src[wrap_coord(-(int64_t)SHRT_MIN,240)*324+2]);
    fk_gfx_clear(99);fk_gfx_warp_v(src,324,dy,0);assert(fk_gfx_get(0,1)==99);
    static const uint8_t tile[12]={1,2,3,0,4,5,6,0,7,8,9,0};
    int m[6]={65536,0,0,0,65536,0};
    fk_gfx_clear(99);fk_gfx_affine(tile,3,3,4,m,-1,0);
    assert(fk_gfx_get(2,2)==9 && fk_gfx_get(3,2)==99 && fk_gfx_get(2,3)==99);
    m[2]=-1;m[5]=-65536;
    fk_gfx_clear(99);fk_gfx_affine(tile,3,3,4,m,9,1);
    assert(fk_gfx_get(0,0)==99 && fk_gfx_get(1,0)==7 && fk_gfx_get(0,1)==3);
    int rows[12]={0,3,0,0,65536,0,-2,4,0,65536,65536,0};
    fk_gfx_clear(99);fk_gfx_span(tile,3,3,4,-1,2,rows,-1,1);
    assert(fk_gfx_get(0,0)==6 && fk_gfx_get(1,0)==4 && fk_gfx_get(3,0)==6 && fk_gfx_get(4,0)==99);
    int extreme[6]={INT_MIN,INT_MAX,INT_MAX,INT_MIN,INT_MIN,INT_MAX};
    fk_gfx_span(tile,3,3,4,239,1,extreme,-1,1);
    fk_gfx_span(tile,3,3,4,INT_MAX,INT_MAX,extreme,-1,1);
    fk_gfx_affine(tile,3,3,4,extreme,-1,1);
    fk_gfx_clear(99);fk_gfx_rotozoom(tile,3,3,4,1,1,0,1000,20,30,-1,0);
    assert(fk_gfx_get(20,30)==5 && fk_gfx_get(19,29)==1 && fk_gfx_get(22,30)==99);
    fk_gfx_clear(99);fk_gfx_rotozoom(tile,3,3,4,1,1,90,1000,20,30,-1,0);
    assert(fk_gfx_get(20,30)==5 && fk_gfx_get(21,30)==2 && fk_gfx_get(20,31)==6);
    fk_gfx_clear(99);fk_gfx_rotozoom(tile,3,3,4,INT_MAX,INT_MIN,INT_MAX,1,INT_MIN,INT_MAX,-1,1);
    assert(fk_gfx_get(0,0)==99);
    fk_gfx_affine(tile,3,3,2,m,-1,1);fk_gfx_warp_h(src,319,dx,sy,-1);fk_gfx_warp_v(src,319,dy,-1);
    assert(fk_gfx_get(0,0)==99);
    /* Every new import must resolve through the normal named export table. */
    assert(frank_gfx_lookup("fk_gfx_warp_h") && frank_gfx_lookup("fk_gfx_warp_v") &&
           frank_gfx_lookup("fk_gfx_affine") && frank_gfx_lookup("fk_gfx_rotozoom") && frank_gfx_lookup("fk_gfx_span"));
}

static int body(void *p){
    (void)p;FrankGfxInfo i;
    assert(!fk_gfx_info(&i) && !i.fb && !fk_gfx_buffer());
    assert(!fk_gfx_open(640,480,16) && !fk_gfx_open(320,200,16));
    fail_alloc=1;assert(!fk_gfx_open(320,240,8));fail_alloc=0;
    allow_enter=false;assert(!fk_gfx_open(320,240,8));allow_enter=true;
    uint8_t *a=fk_gfx_open(320,240,8);assert(a==ram+16 && frank_gfx_active());
    assert(fk_gfx_info(&i) && i.fb==a && i.w==320 && i.h==240 && i.bpp==8 && i.pitch==320 && !i.psram && !i.doubled);
    assert(!fk_gfx_open(320,240,32) && fk_gfx_buffer()==a);
    fk_gfx_clear(1);assert(a[76799]==1);
    fk_gfx_pixel(319,239,7);assert(fk_gfx_get(319,239)==7);assert(fk_gfx_get(320,239)==-1);
    fk_gfx_fill(-2,-2,4,4,3);assert(fk_gfx_get(0,0)==3 && fk_gfx_get(1,1)==3 && fk_gfx_get(2,1)==1);
    fk_gfx_rect(3,4,5,6,9);assert(fk_gfx_get(3,4)==9 && fk_gfx_get(7,9)==9 && fk_gfx_get(4,5)==1);
    fk_gfx_line(INT_MIN,0,INT_MAX,239,4);fk_gfx_line(INT_MIN,30,INT_MAX,30,8);assert(fk_gfx_get(0,30)==8 && fk_gfx_get(319,30)==8);
    fk_gfx_disc(30,30,4,2);assert(fk_gfx_get(30,30)==2);fk_gfx_circle(30,30,5,6);assert(fk_gfx_get(35,30)==6);
    fk_gfx_circle(INT_MIN,INT_MAX,INT_MAX,7);fk_gfx_disc(INT_MAX,INT_MAX,INT_MAX,1);
    const uint8_t b[6]={2,0,4,5,6,7};fk_gfx_blit(-1,100,3,2,b,3,0);
    assert(fk_gfx_get(0,100)==1 && fk_gfx_get(1,100)==4 && fk_gfx_get(0,101)==6);
    fk_gfx_blit(INT_MIN,INT_MAX,3,2,b,3,-1);
    assert(fk_gfx_text(20,20,"F",15,0)==8);
    for(int k=0;k<8;++k)assert(fk_gfx_get(20+k,25)==((k==1 || k==2)?15:0));
    assert(fk_gfx_text(20,20,"Привет, Ελλάδα",15,0)==14*8);
    const uint32_t letters[]={0x41f,0x440,0x438,0x432,0x435,0x442,0,0,0x395,0x3bb,0x3bb,0x3ac,0x3b4,0x3b1};
    for(unsigned i=0;i<14;++i)if(letters[i]){
        const uint8_t *rows=frank_unicode_rows(letters[i]);
        assert(rows!=frank_unicode_rows(0xfffd));
        for(int y=0;y<16;++y)for(int x=0;x<8;++x)
            assert(fk_gfx_get(20+8*i+x,20+y)==((rows[y]>>x&1)?15:0));
    }
    raster_test();
    fk_gfx_palette(4,0x123456);assert(fk_gfx_palette_get(4)==0x123456);
    assert(frank_gfx_run(nested,NULL)==9 && fk_gfx_buffer()==a);
    fail_alloc=1;assert(!fk_gfx_double() && fk_gfx_buffer()==a);fail_alloc=0;
    uint8_t *b2=fk_gfx_double();assert(b2==a+FRANK_GFX_BYTES && !memcmp(a,b2,FRANK_GFX_BYTES));
    assert(fk_gfx_double()==b2 && fk_gfx_info(&i) && i.doubled && i.fb==b2);
    fk_gfx_clear(22);assert(a[0]!=22 && b2[0]==22);
    assert(fk_gfx_flip()==a && page==1 && fk_gfx_flip()==b2 && page==0);
    fk_gfx_close();assert(!frank_gfx_active() && !memcmp(ram,original,sizeof ram));
    capacity=128*1024;assert(fk_gfx_open(320,240,8)==a);assert(!fk_gfx_double());
    return 42; /* implicit cleanup */
}
static int timeout_body(void *p){(void)p;stuck=true;assert(!fk_gfx_open(320,240,8));assert(!frank_gfx_active());stuck=false;return 0;}
static unsigned plane_pixel(const uint8_t *p,unsigned x,unsigned y,unsigned width){
    const uint8_t *v=p+y*(width/2)+(x>>3)*4;
    unsigned bit=7-(x&7),c=0;
    for(unsigned i=0;i<4;++i)c|=((v[i]>>bit)&1u)<<i;
    return c;
}
static int packed_body(void *opaque){
    int w=opaque?800:640,h=opaque?600:480;capacity=256*1024;
    for(unsigned bpp=1;bpp<=4;bpp*=2){
        unsigned mask=(1u<<bpp)-1u;
        /* Every source byte in each position against independent VGA
           plane decoder; no symmetric bit patterns hiding reversal. */
        for(unsigned i=0;i<bpp;++i)for(unsigned j=0;j<256;++j){
            uint8_t b[4]={0};b[i]=(uint8_t)j;
            uint32_t w=plane_word(b,bpp);
            for(unsigned k=0;k<8;++k){
                unsigned expected=(b[(k*bpp)/8]>>(8-bpp-(k*bpp)%8))&mask;
                unsigned got=0;
                for(unsigned plane=0;plane<4;++plane)got|=((w>>(plane*8+7-k))&1u)<<plane;
                assert(got==expected);
            }
        }
        FrankGfxInfo info;
        fail_alloc=1;assert(!fk_gfx_open(w,h,bpp));fail_alloc=0;
        allow_enter=false;assert(!fk_gfx_open(w,h,bpp));allow_enter=true;
        uint8_t *p=fk_gfx_open(w,h,bpp);assert(p && p!=ram+16);
        assert(fk_gfx_info(&info)&&info.psram&&info.pitch==w*(int)bpp/8&&info.w==w&&info.h==h&&info.bpp==(int)bpp);
        assert(!fk_gfx_double() && fk_gfx_buffer()==p);
        p[0]=0x92;fk_gfx_vsync();
        for(unsigned k=0;k<8/bpp;++k)assert(plane_pixel(ram+16,k,0,w)==((0x92>>(8-bpp*(k+1)))&mask));
        fk_gfx_clear(mask);fk_gfx_fill(3,4,13,3,0);fk_gfx_rect(21,22,9,9,0);
        fk_gfx_line(-10,40,w,40,0);fk_gfx_disc(40,50,5,0);fk_gfx_circle(40,50,7,0);
        fk_gfx_pixel(w-1,h-1,0);assert(fk_gfx_get(w-1,h-1)==0&&fk_gfx_get(w,h-1)==-1);
        const uint8_t blit[]={0,1,2,3,4};fk_gfx_blit(0,60,5,1,blit,5,0);
        assert(fk_gfx_get(0,60)==(int)mask&&fk_gfx_get(1,60)==1&&fk_gfx_get(2,60)==(int)(2&mask));
        fk_gfx_text(20,80,"F",mask,0);
        for(int k=0;k<8;++k)assert(fk_gfx_get(20+k,85)==((k==1 || k==2)?(int)mask:0));
        assert(fk_gfx_flip()==p);
        for(unsigned y=0;y<(unsigned)h;++y)for(unsigned x=0;x<(unsigned)w;++x)assert(plane_pixel(ram+16,x,y,w)==(unsigned)fk_gfx_get(x,y));
        /* Direct writes, automatic publication, all raster APIs on packed sources. */
        size_t bytes=(size_t)info.pitch*h;uint8_t *src=malloc(bytes);assert(src);
        memset(src,0,bytes);src[0]=(uint8_t)(mask<<(8-bpp));
        short dx[600]={0},dy[800]={0};dx[0]=1;dy[0]=1;
        fk_gfx_warp_h(src,info.pitch,dx,NULL,-1);assert(fk_gfx_get(w-1,0)==(int)mask&&fk_gfx_get(0,0)==0);
        fk_gfx_warp_v(src,info.pitch,dy,-1);assert(fk_gfx_get(0,1)==(int)mask&&fk_gfx_get(0,0)==0);
        const int m[]={65536,0,0,0,65536,0};fk_gfx_affine(src,w,h,info.pitch,m,-1,0);assert(fk_gfx_get(0,0)==(int)mask);
        fk_gfx_rotozoom(src,w,h,info.pitch,0,0,0,1000,8,8,-1,0);assert(fk_gfx_get(8,8)==(int)mask);
        int rows[]={0,4,0,0,65536,0};fk_gfx_span(src,w,h,info.pitch,100,1,rows,-1,0);assert(fk_gfx_get(0,100)==(int)mask&&fk_gfx_get(1,100)==0);
        free(src);p[0]=0xff;now+=17000;frank_gfx_service();assert(plane_pixel(ram+16,0,0,w)==mask);
        fk_gfx_close();assert(!memcmp(ram,original,sizeof ram));
    }
    capacity=(size_t)w*h/2-1;assert(!fk_gfx_open(w,h,4));
    capacity=128*1024;assert(!fk_gfx_open(w,h,4));
    capacity=256*1024;stuck=true;assert(!fk_gfx_open(w,h,2));stuck=false;
    assert(!memcmp(ram,original,sizeof ram));
    assert(fk_gfx_open(w,h,4));return 42;
}

static int full_body(void *opaque){
    (void)opaque; capacity=256*1024; FrankGfxInfo i;
    uint8_t *a=fk_gfx_open(320,240,16);assert(a==ram+16 && fk_gfx_info(&i) && i.pitch==640 && i.bpp==16 && !i.psram);
    fk_gfx_clear(0x7c00);assert(fk_gfx_get(319,239)==0x7c00 && a[153599]==0x7c);
    fk_gfx_fill(1,2,3,4,0x03e0);assert(fk_gfx_get(3,5)==0x03e0);
    const uint8_t pixels[]={0x1f,0,0xe0,3,0,0x7c};
    fk_gfx_blit(2,10,3,1,pixels,6,-1);assert(fk_gfx_get(4,10)==0x7c00);
    fk_gfx_blit(2,10,3,1,pixels,6,0x1f);assert(fk_gfx_get(2,10)==0x1f);
    int m[]={65536,0,0,0,65536,0};fk_gfx_affine(pixels,3,1,6,m,-1,0);assert(fk_gfx_get(1,0)==0x03e0);
    assert(!fk_gfx_double());fk_gfx_close();assert(!memcmp(ram,original,sizeof ram));
    a=fk_gfx_open(640,480,8);assert(a && fk_gfx_info(&i)&&i.psram&&i.pitch==640&&tail);
    a[0]=42;a[FRANK_GFX_INDEXED_ROWS*640-1]=43;a[FRANK_GFX_INDEXED_ROWS*640]=44;a[479*640+639]=45;
    fk_gfx_vsync();assert(ram[16]==42&&ram[16+FRANK_GFX_INDEXED_ROWS*640-1]==43&&tail[0]==44&&tail[(480-FRANK_GFX_INDEXED_ROWS)*640-1]==45);
    assert(!fk_gfx_double());fk_gfx_close();assert(!tail && !memcmp(ram,original,sizeof ram));
    return 42;
}
int main(void){
    for(size_t i=0;i<sizeof ram;++i)ram[i]=(uint8_t)(i*17u+i/256u);
    memcpy(original,ram,sizeof ram);
    assert(frank_gfx_run(body,NULL)==42 && !frank_gfx_active());
    assert(!memcmp(ram,original,sizeof ram) && entered==left && allocs==frees);
    assert(frank_gfx_run(timeout_body,NULL)==0 && !memcmp(ram,original,sizeof ram));
    assert(entered==left && allocs==frees && frank_gfx_lookup("fk_gfx_open") && !frank_gfx_lookup("missing"));
    assert(frank_gfx_run(packed_body,NULL)==42 && !frank_gfx_active());
    assert(!memcmp(ram,original,sizeof ram) && entered==left && allocs==frees);
    assert(frank_gfx_run(packed_body,ram)==42 && !frank_gfx_active());
    assert(!memcmp(ram,original,sizeof ram) && entered==left && allocs==frees);
    assert(frank_gfx_run(full_body,NULL)==42 && allocs==frees && entered==left);
    puts("Frank gfx host test OK (all local modes)");
}
