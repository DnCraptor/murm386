/* Host test of real input.c, with the same board/BIOS stubs as input_host_test.c.
 * Build with NESPAD_GPIO_CLK and USB_HID_ENABLED in board_config.h. */
#include "../../src/compat/frank/frank_input.h"
#include <assert.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include "nespad.h"
#include "usbgamepad.h"

static unsigned flushes;
static bool terminated,nes_enabled,usb_enabled,usb_present;
static uint8_t usb_dpad;
static uint16_t usb_buttons;
uint32_t nespad_state,nespad_state2;
uint32_t arm_elf_yield(void){return 0;}
bool terminate_requested(void){return terminated;}
int frank_bios_key_poll(uint16_t *ax,uint8_t *flags){(void)ax;(void)flags;return 0;}
void frank_bios_key_flush(void){++flushes;}
int config_get_nes_joystick(void){return nes_enabled;}
int config_get_usb_joystick(void){return usb_enabled;}
int usbgamepad_get_full(unsigned n,uint8_t *dpad,uint16_t *buttons)
{
    if(n || !usb_present)return 0;
    *dpad=usb_dpad;*buttons=usb_buttons;return 1;
}
static int run(void *opaque)
{
    (void)opaque;
    uint8_t r[8];int k[7],v[6],lx,ly;
    assert(frank_input_app_keys_raw(r)==1 && r[0]==2 && r[1]==0 && r[2]==4);
    frank_input_key(1,48); /* B */
    frank_input_key(1,0xe048); /* up */
    assert(frank_input_app_keys_raw(r)==3 && r[2]==4 && r[3]==5 && r[4]==0x52);
    assert(frank_input_app_keys_held(k)==3 && k[0]==0x80 && k[1]=='B' && k[2]=='A' && k[6]==8);
    /* Repeat moves key to newest, as the upstream PicoMite ABI. */
    frank_input_key(1,30);
    assert(frank_input_app_keys_held(k)==3 && k[0]=='A');
    frank_input_key(0,30);frank_input_key(0,48);frank_input_key(0,0xe048);
    frank_input_key(0,42);frank_input_key(1,97);frank_input_key(1,54);
    assert(frank_input_app_keys_raw(r)==0 && r[0]==0x30);
    assert(frank_input_app_keys_held(k)==0 && k[6]==160);
    frank_input_key(0,97);frank_input_key(0,54);
    frank_input_key(1,2);frank_input_key(1,12);frank_input_key(1,40);
    assert(frank_input_app_keys_held(k)==3 && k[0]=='\'' && k[1]=='-' && k[2]=='1');
    frank_input_key(1,42);
    assert(frank_input_app_keys_held(k)==3 && k[0]=='"' && k[1]=='_' && k[2]=='!');
    frank_input_key(0,2);frank_input_key(0,12);frank_input_key(0,40);frank_input_key(0,42);
    /* Queue overflow must not leave released keys in the snapshot. */
    for(int i=0;i<100;++i)frank_input_key(i&1,30);
    frank_input_key(0,30);assert(frank_input_app_keys_raw(r)==0);
    for(int i=2;i<=8;++i)frank_input_key(1,i);
    assert(frank_input_app_keys_raw(r)==6 && r[2]==0x1f && r[7]==0x24);
    for(int i=2;i<=8;++i)frank_input_key(0,i);
    assert(frank_input_app_keys_raw(r)==0);
    /* Snapshot didn't consume the raw event queue. */
    int (*event)(void *)=(void *)frank_input_lookup("fk_key_event");
    uint8_t ev[4];assert(event(ev)==1);
    assert(frank_input_app_gamepad(1,NULL,NULL)==-1);
    usb_enabled=usb_present=true;usb_dpad=9;usb_buttons=0x41;
    assert(frank_input_app_gamepad(1,&lx,&ly)==(128|64|8192|2) && lx==128 && ly==128);
    assert(frank_input_app_gamepad_axes(1,v)==(128|64|8192|2) && v[0]==128 && v[3]==128 && v[4]==0 && v[5]==0);
    assert(frank_input_app_gamepad(2,NULL,NULL)==-1 && frank_input_app_gamepad(3,NULL,NULL)==-1);
    nes_enabled=true;nespad_state2=DPAD_A|DPAD_LT|DPAD_SELECT;
    assert(frank_input_app_gamepad(2,NULL,NULL)==(2048|16|8));
    usb_present=false;nes_enabled=false;
    assert(frank_input_app_gamepad(1,NULL,NULL)==-1);
    terminated=true;assert(frank_input_app_keys_raw(r)==0 && r[0]==0);terminated=false;
    return 42;
}
int main(void)
{
    uint8_t r[8];frank_input_key(1,42);frank_input_key(1,30);
    assert(frank_input_app_keys_raw(r)==0);
    assert(frank_input_run(run,NULL)==42 && flushes==1);
    puts("APP input: OK");
}
