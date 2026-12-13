/* Frank ABI interactive text smoke test, build with fkcc or equivalent. */
extern int printf(const char *,...);
extern int puts(const char *);
extern int fk_text_cols(void),fk_text_rows(void);
extern void fk_text_put(int,int,unsigned,int);
extern int fk_text_puts(int,int,const char *,int);
extern void fk_text_fill(int,int,int,int,unsigned,int);
extern void fk_text_attr(int),fk_text_clear(int),fk_text_cursor(int);
extern void fk_text_goto(int,int),fk_text_at(int,int),fk_text_where(int *,int *);
extern void fk_text_window(int,int,int,int),fk_color(int,unsigned);
typedef struct { unsigned code; unsigned char mods,hid,pad[2]; } fk_key_t;
extern void fk_key_wait(fk_key_t *);
int main(int argc,char **argv)
{
    if(argc>1 && argv[1][0]=='r') {
        puts("Frank redirect: UTF-8 \xc2\xbd");
        printf("\033[31mraw ANSI\033[0m\n");
        return 42;
    }
    int cols=fk_text_cols(),rows=fk_text_rows();
    if(cols<40 || rows<20){puts("Unsupported text mode");return 1;}
    fk_text_clear(0x17);
    fk_text_cursor(0);
    fk_text_puts(2,1,"Frank UTF-8",0x1f);
    fk_text_puts(2,2,"UTF-8: \xc2\xbd \xc2\xbc \xce\xb1 \xce\xa9 \xe2\x94\x80\xe2\x94\x82\xe2\x94\x8c\xe2\x94\x90",0x1e);
    fk_text_puts(2,3,"DOS geometry; window and palette",0x1b);
    for(int i=0;i<16;++i)fk_text_fill(2+i*2,4,2,1,' ',i<<4);
    fk_text_put(1,6,0x250c,0x1f);fk_text_fill(2,6,34,1,0x2500,0x1f);fk_text_put(36,6,0x2510,0x1f);
    fk_text_put(1,13,0x2514,0x1f);fk_text_fill(2,13,34,1,0x2500,0x1f);fk_text_put(36,13,0x2518,0x1f);
    fk_text_fill(1,7,1,6,0x2502,0x1f);fk_text_fill(36,7,1,6,0x2502,0x1f);
    fk_text_window(2,7,34,6);fk_text_attr(0x2f);
    for(int i=1;i<=9;++i)printf("Line %d\n",i);
    fk_text_at(12,5);printf("\033[31mANSI red\033[0m");
    int x,y;fk_text_where(&x,&y);
    fk_text_goto(2,15);fk_text_attr(0x1f);printf("Window cursor: %d,%d (expected 20,5)\n",x,y);
    fk_text_puts(2,16,"Привет, Ελλάδα, ½ + ¼ = ¾",0x1e);
    fk_text_goto(2,17);puts("Ёё Іі Її Єє Ґґ €  №");
    fk_color(1,0x203070);
    fk_text_goto(2,rows-2);fk_text_attr(0x1f);puts("Press a key to finish");
    fk_key_t k;fk_key_wait(&k);
    fk_text_goto(0,rows-1);fk_text_attr(7);fk_text_cursor(1);
    return x==20 && y==5?42:2;
}
