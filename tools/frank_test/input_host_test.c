/* Host test: compile input.c with a Pico/board stub and the backend below. */
#include "../../src/compat/frank/frank_input.h"
#include <assert.h>
#include <stdbool.h>
#include <limits.h>
#include <stddef.h>
#include <stdio.h>
#include "nespad.h"

typedef struct { uint32_t code; uint8_t mods,hid,pad[2]; } Key;
typedef struct { uint8_t hid,down,mods,pad; } Raw;
static int (*key_get)(Key *);
static void (*key_wait)(Key *);
static int (*key_event)(Raw *);
static int (*break_requested)(void);
static int (*mouse)(int *,int *,int *,int *);
static unsigned (*pad)(int);
static unsigned service_calls, flush_calls;
static bool terminated;
static uint16_t bios_ax;
static uint8_t bios_flags;
static bool bios_pending;
uint32_t nespad_state,nespad_state2;
static int nes_enabled=1,usb_enabled=1;
static uint8_t usb_dpad;
static uint16_t usb_buttons;
static bool usb_present;
uint32_t arm_elf_yield(void) { return ++service_calls; }
bool terminate_requested(void) { return terminated; }
int frank_bios_key_poll(uint16_t *ax,uint8_t *flags)
{
    if(!bios_pending)return 0;
    *ax=bios_ax;*flags=bios_flags;bios_pending=false;return 1;
}
void frank_bios_key_flush(void) { ++flush_calls;bios_pending=false; }
int config_get_nes_joystick(void) { return nes_enabled; }
int config_get_usb_joystick(void) { return usb_enabled; }
int usbgamepad_get_full(unsigned n,uint8_t *dpad,uint16_t *buttons)
{
    if(!usb_present||n)return 0;
    *dpad=usb_dpad;*buttons=usb_buttons;return 1;
}
static Key cooked(uint16_t ax,uint8_t flags)
{
    Key k;
    bios_ax=ax;bios_flags=flags;bios_pending=true;
    assert(key_get(&k)==1 && !bios_pending && !k.pad[0] && !k.pad[1]);
    return k;
}
static int child(void *opaque)
{
    (void)opaque;
    Raw e;
    assert(!key_event(&e));
    frank_input_key(1,48);
    assert(key_event(&e)&&e.hid==5);
    frank_input_mouse(3,4,0,2);
    assert(mouse(NULL,NULL,NULL,NULL));
    return 77;
}
static int run(void *opaque)
{
    (void)opaque;
    Raw e;
    Key k;
    int x,y,w,b;
    assert(!key_event(&e));
    assert(!key_get(&k));
    /* Left Shift was held before this process started. */
    frank_input_key(1,30);frank_input_key(0,30);frank_input_key(0,42);
    assert(key_event(&e)&&e.hid==4&&e.down==1&&e.mods==1&&!e.pad);
    assert(key_event(&e)&&e.hid==4&&e.down==0&&e.mods==1);
    assert(key_event(&e)&&e.hid==0xe1&&e.down==0&&e.mods==0);
    assert(!key_event(&e));
    frank_input_key(1,29);frank_input_key(1,97);frank_input_key(0,29);
    assert(key_event(&e)&&e.mods==2);assert(key_event(&e)&&e.mods==2);assert(key_event(&e)&&e.mods==2);
    frank_input_key(1,46);assert(break_requested());assert(!break_requested());
    assert(key_event(&e)&&e.hid==6&&e.mods==2);
    frank_input_key(0,97);assert(key_event(&e)&&e.mods==0);
    frank_input_key(1,0xe048);assert(key_event(&e)&&e.hid==0x52);
    frank_input_key(1,-1);frank_input_key(1,9999);assert(!key_event(&e));
    k=cooked(0x1e61,0);assert(k.code=='a'&&k.hid==4&&k.mods==0);
    k=cooked(0x1e41,2);assert(k.code=='A'&&k.mods==1);
    k=cooked(0x2e03,0);assert(k.code=='c'&&k.mods==2);
    k=cooked(0x1e00,0);assert(k.code=='a'&&k.mods==4);
    k=cooked(0x48e0,0);assert(k.code==0x110000&&k.hid==0x52);
    k=cooked(0x5400,0);assert(k.code==0x11000a&&k.mods==1);
    k=cooked(0x8a00,0);assert(k.code==0x110015&&k.mods==2&&k.hid==0x45);
    k=cooked(0xe00d,0);assert(k.code==13&&k.hid==0x58);
    k=cooked(0,0);assert(k.code==0x110016&&k.hid==0x48);
    frank_input_key(1,119);assert(key_get(&k)&&k.code==0x110016&&!k.mods);
    assert(key_event(&e)&&e.hid==0x48);
    bios_ax=0x1e61;bios_pending=true;key_wait(&k);assert(k.code=='a');
    assert(!mouse(&x,&y,&w,&b)&&b==1);
    frank_input_mouse(5,-3,1,3);frank_input_mouse(-2,5,-2,2);
    assert(mouse(&x,&y,&w,&b)&&x==3&&y==2&&w==-1&&b==2);
    assert(!mouse(&x,&y,&w,&b)&&x==0&&y==0&&w==0&&b==2);
    frank_input_mouse(INT_MAX,INT_MIN,INT_MAX,2);frank_input_mouse(1,-1,1,2);
    assert(mouse(&x,&y,&w,&b)&&x==INT_MAX&&y==INT_MIN&&w==INT_MAX);
    nespad_state=DPAD_B|DPAD_UP|DPAD_START|DPAD_Y;
    nespad_state2=DPAD_A|DPAD_LT|DPAD_SELECT;
    usb_present=true;usb_dpad=8;usb_buttons=0x25;
    assert(pad(0)==(0x1051|0x258));
    assert(pad(1)==0x2120);assert(pad(-1)==0&&pad(2)==0);
    usb_enabled=0;assert(pad(0)==0x1051);
    nes_enabled=0;assert(pad(0)==0);
    frank_input_key(1,30);
    assert(frank_input_run(child,NULL)==77);
    assert(key_event(&e)&&e.hid==4);
    assert(!key_event(&e));
    assert(!mouse(&x,&y,&w,&b)&&b==2);
    /* Queue is bounded: new input retained and old events dropped. */
    for(unsigned i=0;i<70;++i)frank_input_key(i&1,30);
    unsigned n=0;while(key_event(&e))++n;assert(n==64);
    terminated=true;key_wait(&k);assert(!k.code);terminated=false;
    assert(service_calls>0);
    return 42;
}
int main(void)
{
    key_get=(void *)frank_input_lookup("fk_key_get");
    key_wait=(void *)frank_input_lookup("fk_key_wait");
    key_event=(void *)frank_input_lookup("fk_key_event");
    break_requested=(void *)frank_input_lookup("fk_break_requested");
    mouse=(void *)frank_input_lookup("fk_mouse");pad=(void *)frank_input_lookup("fk_pad");
    assert(key_get&&key_wait&&key_event&&break_requested&&mouse&&pad);
    assert(!frank_input_lookup("not_exported"));
    frank_input_key(1,42);frank_input_mouse(0,0,0,1);
    assert(frank_input_run(run,NULL)==42);
    assert(flush_calls==2);
    assert(!key_get(NULL)&&!key_event(NULL));
    puts("Frank input host test OK");
}
