/* Test the Frank terminal with a fake BIOS text surface and FDOS handles. */
#include <assert.h>
#include <limits.h>
#include <stdio.h>
#include <string.h>
#include "../../src/compat/frank/text.c"
static FrankTextSurface screen={.cols=80,.rows=25,.mode=3,.shape=0x0607};
static uint16_t cells[25][80];
static unsigned colors[16], codepage=437, column, yields, checks;
static bool console=true, stopped=false, text_mode=true, graphics=false;
bool frank_gfx_active(void){return graphics;}
bool frank_bios_text_surface(FrankTextSurface *s){*s=screen;return text_mode;}
void frank_bios_text_span(const FrankTextSurface *s,int x,int y,int n,uint8_t g,uint8_t a)
{ assert(x>=0 && y>=0 && x+n<=(int)s->cols && y<(int)s->rows && n>0);for(int i=0;i<n;++i)cells[y][x+i]=(uint16_t)(g|((unsigned)a<<8)); }
void frank_bios_text_scroll(const FrankTextSurface *s,int x,int y,int w,int h,uint8_t a)
{ for(int r=0;r<h-1;++r)memmove(&cells[y+r][x],&cells[y+r+1][x],(size_t)w*2);frank_bios_text_span(s,x,y+h-1,w,' ',a); }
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
static int nested(void *p)
{
    (void)p;fk_text_cursor(1);fk_color(1,0xabcdef);fk_text_attr(0x56);emit("N");return 9;
}
static int body(void *p)
{
    (void)p;int x,y;
    assert(fk_text_cols()==80 && fk_text_rows()==25);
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
    return 42;
}
int main(void)
{
    colors[1]=0x123456;
    assert(frank_text_run(body,NULL)==42);
    assert(screen.shape==0x0607 && colors[1]==0x123456 && yields==checks);
    assert(frank_text_console_write(1,(const unsigned char *)"X",1)==-1);
    puts("Frank text host test OK");return 0;
}
