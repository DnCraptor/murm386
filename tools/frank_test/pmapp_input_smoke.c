/* Standalone PicoMite APP input UAT, no private CRT/libc. Escape or Ctrl+C exits. */
#include "../../src/compat/frank/pmapp_abi.h"
static void hex(const struct pmapp_services *v, unsigned n, unsigned digits)
{
    while (digits) {
        unsigned d=(n>>(4u*--digits))&15u;
        v->con_putc(d<10?'0'+d:'A'+d-10);
    }
}
__attribute__((section(".text.entry")))
int app_start(pmapp_start *s)
{
    const struct pmapp_services *v=s->svc;
    uint8_t old[8]={0};
    int old_pad[2]={-2,-2};
    v->con_puts("APP input test; press/release keys and pad buttons. ESC exits.\r\n");
    while (!v->poll()) {
        uint8_t r[8];int keys[7];
        int n=v->keys_raw(r),k=v->keys_held(keys),changed=0;
        for (unsigned i=0;i<8;++i) if(r[i]!=old[i]) changed=1;
        if (changed) {
            v->con_puts("HID: ");
            for (unsigned i=0;i<8;++i) {hex(v,r[i],2);v->con_putc(' ');old[i]=r[i];}
            v->con_puts(" KEYDOWN: ");
            for (unsigned i=0;i<7;++i) {hex(v,(unsigned)keys[i],2);v->con_putc(' ');}
            v->con_puts(" n=");hex(v,(unsigned)n,1);v->con_putc('/');hex(v,(unsigned)k,1);
            v->con_puts("\r\n");
        }
        for (int i=0;i<2;++i) {
            int pad=v->gamepad(i+1,0,0);
            if(pad!=old_pad[i]) {
                old_pad[i]=pad;v->con_puts("PAD ");hex(v,(unsigned)i+1,1);v->con_puts(": ");
                if(pad<0)v->con_puts("absent");else hex(v,(unsigned)pad,4);
                v->con_puts("\r\n");
            }
        }
        for (int i=2;i<8;++i) if(r[i]==0x29) return 42;
        v->delay_us(20000);
    }
    return 43;
}
