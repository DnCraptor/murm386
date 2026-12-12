/* Frank ABI interactive input smoke test; build with fkcc or equivalent
 * ARM Cortex-M33 Thumb softfp ET_REL toolchain. */
#include <stdint.h>
typedef struct { unsigned code; unsigned char mods,hid,pad[2]; } fk_key_t;
typedef struct { unsigned char hid,down,mods,pad; } fk_keyev_t;
extern int printf(const char *, ...);
extern int puts(const char *);
extern int fk_key_get(fk_key_t *);
extern void fk_key_wait(fk_key_t *);
extern int fk_key_event(fk_keyev_t *);
extern int fk_break_requested(void);
extern int fk_mouse(int *,int *,int *,int *);
extern unsigned fk_pad(int);
extern void fk_sleep_ms(unsigned);

int main(void)
{
    fk_key_t k;
    puts("Frank input stage 3a: press a key to start (Esc to exit)");
    fk_key_wait(&k);
    if(k.code==27 || !k.code)return 42;
    printf("WAIT code=%x hid=%02x mods=%x\n",k.code,k.hid,k.mods);
    puts("Keys/raw, mouse, pads; ESC exits, Ctrl+C/Break aborts");
    unsigned prev0=~0u,prev1=~0u;
    for(;;) {
        if(fk_break_requested())return 43;
        fk_keyev_t e;
        while(fk_key_event(&e))
            printf("RAW hid=%02x %s mods=%x\n",e.hid,e.down?"down":"up",e.mods);
        while(fk_key_get(&k)) {
            printf("KEY code=%x hid=%02x mods=%x\n",k.code,k.hid,k.mods);
            if(k.code==27)return 42;
        }
        int x,y,w,b;
        if(fk_mouse(&x,&y,&w,&b))printf("MOUSE %d %d wheel=%d buttons=%x\n",x,y,w,b);
        unsigned p0=fk_pad(0),p1=fk_pad(1);
        if(p0!=prev0||p1!=prev1) {
            printf("PAD 0=%04x 1=%04x\n",p0,p1);
            prev0=p0;prev1=p1;
        }
        fk_sleep_ms(20);
    }
}
