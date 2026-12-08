/* cc -std=c11 -Wall -Wextra -Werror test_display_modes.c -o /tmp/test_display_modes */
#include <assert.h>
#include <stdio.h>
#include "display_modes.h"

int main(void)
{
    const unsigned base = DISPLAY_VBE100 | DISPLAY_VBE102;
    const unsigned all = base | DISPLAY_VBE101 | DISPLAY_VBE103 |
                         DISPLAY_VGA320 | DISPLAY_VGA800;
    assert(display_find("",0,0,0,0) == 0);
    assert(display_find("",640,480,262144,base) == 1);
    assert(display_find("",640,400,262144,base) == 2);
    assert(display_find("vga",0,0,262144,base) == 1);
    assert(display_find("vbe8",0,0,524288,all) == 2);
    assert(display_find("VBE8",640,480,524288,all) == 3);
    assert(display_find("VBE8",800,600,524288,all) == 4);
    assert(display_find("VBE8",800,600,524288,all & ~DISPLAY_VBE103) == DISPLAY_CUSTOM);
    assert(display_find("VBE8",800,600,479999,all) == DISPLAY_CUSTOM);
    assert(display_find("VBE8",320,200,64000,0) == 5);
    assert(display_find("VGA800.DRV",0,0,524288,all) == 6);
    assert(display_find("VGA800.DRV",0,0,524288,all & ~DISPLAY_VGA800) == DISPLAY_CUSTOM);
    assert(display_find("VGA800.DRV",0,0,524288,all & ~DISPLAY_VBE102) == DISPLAY_CUSTOM);
    assert(display_find("VGA320.DRV",0,0,524288,all) == 7);
    assert(display_find("VGA320.DRV",320,200,524288,all) == 8);
    assert(display_find("VGA320.DRV",320,240,524288,all & ~DISPLAY_VBE100) == DISPLAY_CUSTOM);
    assert(display_find("VGA320.DRV",0,0,524288,all & ~DISPLAY_VBE100) == DISPLAY_CUSTOM);
    assert(display_find("CUSTOM.DRV",640,480,524288,all) == DISPLAY_CUSTOM);
    assert(display_find("",640,0,524288,all) == DISPLAY_CUSTOM);
    for (unsigned caps = 0; caps < 64; ++caps) {
        assert(display_available(0,0,caps));
        assert(display_available(DISPLAY_CUSTOM,0,caps));
        for (unsigned i = 1; i < DISPLAY_CUSTOM; ++i) {
            const control_display_mode *m = &display_modes[i];
            assert(!display_available(i,m->bytes-1,caps));
            assert(display_available(i,m->bytes,caps) == ((caps & m->required)==m->required));
        }
    }
    puts("CONTROL display mode catalogue: PASS");
    return 0;
}
