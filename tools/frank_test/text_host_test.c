/* Test the Frank terminal with a fake BIOS text surface and FDOS handles. */
#include <assert.h>
#include <limits.h>
#include <stdio.h>
#include <string.h>
#include "../../drivers/vga/font8x16.c"
#include "../../src/compat/frank/unicode.c"
#include "../../src/compat/frank/text.c"
static FrankTextSurface screen={.cols=80,.rows=25,.mode=3,.shape=0x0607};
static uint16_t cells[25][80];
static unsigned colors[16], codepage=437, column, yields, checks;
static bool console=true, stopped=false, text_mode=true, graphics=false;
bool frank_gfx_active(void){return graphics;}
bool frank_bios_text_surface(FrankTextSurface *s){*s=screen;return text_mode;}
void frank_bios_text_span(const FrankTextSurface *s,int x,int y,int n,uint8_t g,uint8_t a)
{ assert(x>=0 && y>=0 && x+n<=(int)s->cols && y<(int)s->rows && n>0);for(int i=0;i<n;++i){
    frank_overlay_erase(y*s->cols+x+i);
    cells[y][x+i]=(uint16_t)(g|((unsigned)a<<8));
} }
void frank_bios_text_scroll(const FrankTextSurface *s,int x,int y,int w,int h,uint8_t a)
{
    for(int r=0;r<h-1;++r){
        memmove(&cells[y+r][x],&cells[y+r+1][x],(size_t)w*2);
        unsigned dst=0xb8000+2*((y+r)*s->cols+x);
        frank_overlay_copy(dst,dst+2*s->cols,2*w);
    }
    frank_bios_text_span(s,x,y+h-1,w,' ',a);
}
void frank_bios_text_cursor(const FrankTextSurface *s,int x,int y)
{assert(x>=0 && y>=0 && x<(int)s->cols && y<(int)s->rows);screen.x=x;screen.y=y;}
void frank_bios_text_shape(uint16_t shape){screen.shape=shape;}
bool frank_bios_text_color(unsigned i,unsigned rgb,uint32_t *saved){assert(i<16);*saved=(i<<24)|colors[i];colors[i]=rgb&0xffffff;return true;}
void frank_bios_text_restore_color(uint32_t saved){colors[saved>>24]=saved&0xffffff;}
bool frank_fd_is_console(int h){return console && (h==1||h==2);}
unsigned frank_fd_text_codepage(void){return codepage;}
void frank_fd_text_column(unsigned c){column=c;}
void frank_fd_text_service(int h){assert(h==1||h==2);++checks;}
uint32_t arm_elf_yield(void){return ++yields;}
bool terminate_requested(void){return stopped;}
static void emit(const char *s){size_t n=strlen(s);assert(frank_text_console_write(1,(const unsigned char *)s,n)==(long)n);}
static void check_cell(unsigned x,unsigned y,uint32_t cp)
{
    const uint8_t *rows=frank_unicode_rows(cp);
    assert(rows!=frank_unicode_rows(0xfffd));
    if(cp==0x041f)rows=font_8x16+0x8f*16;
    if(cp==0x0410)rows=font_8x16+0x80*16;
    for(unsigned r=0;r<16;++r){
        uint8_t bits;
        assert(frank_overlay_row(y*80+x,(uint8_t)cells[y][x],r,16,&bits));
        assert(bits==rows[r]);
    }
}
static void unicode_test(void)
{
    uint8_t bits;
    for(int i=0;i<2;++i){
        codepage=i?866:437;
        fk_text_goto(0,18);
        emit("Привет, Ελλάδα, ½ + ¼ = ¾");
        check_cell(0,18,0x41f);check_cell(8,18,0x395);check_cell(11,18,0x3ac);
        check_cell(16,18,0xbd);check_cell(20,18,0xbc);check_cell(24,18,0xbe);
        assert(!frank_overlay_row(18*80+6,',',0,16,&bits));
        assert(fk_text_puts(0,19,"ЁёІіЇїЄєҐґ€",7)==11);
        check_cell(0,19,0x401);check_cell(2,19,0x406);check_cell(5,19,0x457);
        check_cell(7,19,0x454);check_cell(8,19,0x490);check_cell(10,19,0x20ac);
        fk_text_window(10,20,5,2);emit("a\n");emit("\xd0");emit("\x90\n");
        check_cell(10,20,0x410);
        assert(!frank_overlay_row(21*80+10,' ',0,16,&bits));
    }
    codepage=437;
    fk_text_goto(0,0);
}
static int nested(void *p)
{
    (void)p;fk_text_cursor(1);fk_color(1,0xabcdef);fk_text_attr(0x56);emit("N");return 9;
}
static int body(void *p)
{
    (void)p;int x,y;
    assert(fk_text_cols()==80 && fk_text_rows()==25);
    unicode_test();
    fk_text_clear(0x17);assert(cells[24][79]==0x1720);
    fk_text_put(0,0,0x2500,0x1f);assert(cells[0][0]==0x1fc4);
    assert(fk_text_puts(1,0,"\xc2\xbd\xce\xb1",0x2f)==2);
    assert(cells[0][1]==0x2fab && cells[0][2]==0x2fe0);
    codepage=866;fk_text_put(3,0,0x0410,0x07);assert(cells[0][3]==0x0780);codepage=437;
    fk_text_fill(-2,1,5,2,'x',0x5a);assert(cells[1][0]==0x5a78 && cells[2][2]==0x5a78 && cells[2][3]==0x1720);
    fk_text_fill(INT_MAX,INT_MIN,INT_MAX,INT_MAX,'!',0);fk_text_put(INT_MIN,INT_MAX,'!',0);
    fk_text_window(10,5,4,2);fk_text_attr(0x2e);emit("abc\ndef\nghi");
    assert(cells[5][10]==0x2e64 && cells[5][12]==0x2e66 && cells[6][10]==0x2e67 && cells[6][12]==0x2e69);
    assert(cells[5][9]==0x1720 && cells[5][14]==0x1720);
    fk_text_where(&x,&y);assert(x==3&&y==1&&column==13);
    fk_text_at(0,0);emit("\x1b[31mR");assert(cells[5][10]==0x2c52);
    emit("\x1b[2J");assert(cells[5][10]==0x2c20 && cells[6][13]==0x2c20);
    fk_text_goto(2,3);fk_text_where(&x,&y);assert(x==2 && y==3);
    fk_text_attr(7);emit("\xc2");emit("\xbd");assert(cells[3][2]==0x07ab);
    emit("\xe2X");assert(cells[3][3]==0x073f && cells[3][4]==0x0758);
    fk_text_cursor(0);fk_color(1,0x112233);fk_color(1,0x223344);assert(screen.shape==0x2607 && colors[1]==0x223344);
    assert(frank_text_run(nested,NULL)==9);assert(screen.shape==0x2607 && colors[1]==0x223344);
    emit("P");assert(cells[3][6]==0x0750);
    console=false;assert(frank_text_console_write(1,(const unsigned char *)"abc",3)==-1);
    console=true;text_mode=false;assert(frank_text_console_write(1,(const unsigned char *)"abc",3)==-1);text_mode=true;
    assert(frank_text_console_write(3,(const unsigned char *)"abc",3)==-1);
    graphics=true;text_mode=false;
    assert(frank_text_console_write(1,(const unsigned char *)"abc",3)==3);
    console=false;assert(frank_text_console_write(1,(const unsigned char *)"abc",3)==-1);
    graphics=false;text_mode=true;console=true;
    const char *s="\xc2\xbd\xe2X";
    assert(frank_text_next_utf8(&s)==0xbd && frank_text_next_utf8(&s)==0xfffd && frank_text_next_utf8(&s)=='X' && !*s);
    assert(frank_text_lookup("fk_text_window") && !frank_text_lookup("missing"));
    stopped=true;assert(frank_text_console_write(1,(const unsigned char *)"abc",3)==0);stopped=false;
    codepage=866;
    fk_text_put(0,0,0x0410,7);
    return 42;
}
int main(void)
{
    colors[1]=0x123456;
    assert(frank_text_run(body,NULL)==42);
    assert(screen.shape==0x0607 && colors[1]==0x123456 && yields==checks);
    assert(frank_text_console_write(1,(const unsigned char *)"X",1)==-1);
    check_cell(0,0,0x410); /* still visible at DOS prompt */
    assert(cells[0][0]==0x0780);
    uint8_t bits;
    frank_overlay_erase(0); /* same byte written by DOS uses the loaded VGA font */
    assert(!frank_overlay_row(0,0x80,0,16,&bits));
    frank_overlay_reset();
    for(unsigned i=1;i<=FRANK_TEXT_SLOTS;++i)
        frank_overlay_span(2048,i,1,0x9f+i,'?');
    frank_overlay_span(2048,0,1,0x20ac,'?');
    assert(!frank_overlay_row(2048,'?',0,16,&bits));
    /* The whole Cyrillic alphabet and box drawing still work with a full cache. */
    for(unsigned i=0;i<64;++i){
        unsigned index=i<48?0x80+i:0xe0+i-48;
        frank_overlay_span(2048,1999,1,0x410+i,'?');
        for(unsigned y=0;y<16;++y)
            assert(frank_overlay_row(4047,'?',y,16,&bits) && bits==font_8x16[index*16+y]);
    }
    for(unsigned i=0xb0;i<=0xdf;++i){
        frank_overlay_span(2048,1999,1,cp437[i-128],i);
        for(unsigned y=0;y<16;++y)
            assert(frank_overlay_row(4047,i,y,16,&bits) && bits==font_8x16[i*16+y]);
    }
    frank_overlay_erase(2049);
    frank_overlay_span(2048,0,1,0x20ac,'?');
    assert(frank_overlay_row(2048,'?',4,16,&bits) && bits==frank_unicode_rows(0x20ac)[4]);
    assert(!frank_overlay_row(0,'?',4,16,&bits));
    frank_overlay_reset();
    assert(!frank_overlay_row(2048,'?',4,16,&bits));
    /* Full 80x25, then recycle an emptied block at the end of 80x50. */
    frank_overlay_span(0,0,2000,0x0410,0x80);
    for(unsigned i=0;i<2000;++i)
        assert(frank_overlay_row(i,0x80,4,16,&bits) && bits==font_8x16[0x800+4]);
    frank_overlay_span(0,2016,1,0x0410,0x80);
    frank_overlay_span(0,3999,1,0x0410,0x80);
    assert(!frank_overlay_row(3999,0x80,4,16,&bits));
    for(unsigned i=0;i<32;++i)frank_overlay_erase(i);
    frank_overlay_span(0,3999,1,0x0410,0x80);
    assert(frank_overlay_row(3999,0x80,4,16,&bits));
    assert(!frank_overlay_row(31,0x80,4,16,&bits));
    assert(!frank_overlay_row(3999,0x81,4,16,&bits));
    puts("Frank text host test OK");return 0;
}
