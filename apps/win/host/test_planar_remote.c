/* Test the real planar driver with a direct pointer and a mock remote API.
 * cc -std=c11 -O2 -Wall -Wextra -Werror -Iapps/win/ddi \
 *   apps/win/host/test_planar_remote.c -o test_planar_remote
 * Repeat with -DPLANAR_TEST_640 for the built-in VGA driver. */
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef PLANAR_TEST_640
#define PLANAR_W 640
#define PLANAR_H 480
#define PLANAR_MODE 0x12
#else
#define PLANAR_W 800
#define PLANAR_H 600
#define PLANAR_MODE 0x102
#endif
#define PLANAR_DRIVER test_display
#define PLANAR_NAME "test"
#define PLANAR_DESC "test"
static uint32_t direct_data[PLANAR_W*PLANAR_H/8], remote_data[PLANAR_W*PLANAR_H/8];
static bool remote, unavailable;
static int mode=3;
static unsigned packets;
static uint8_t *hw_vram(uint32_t *size) {
    *size=remote?0:sizeof direct_data;
    return remote?NULL:(uint8_t *)direct_data;
}
static uint32_t hw_remote_vram_size(void) { return unavailable?0:sizeof remote_data; }
static int hw_remote_vram_write(uint32_t off,const void *src,size_t len) {
    assert(!(off&3u) && !(len&3u) && len<=PLANAR_W/2u);
    assert(off<=sizeof remote_data && len<=sizeof remote_data-off);
    memcpy((uint8_t *)remote_data+off,src,len);++packets;return 1;
}
static int hw_get_mode(void) { return mode; }
static int hw_set_mode(int m) { mode=m; return 0; }
static void hw_set_attr(int a,int v) { (void)a;(void)v; }
static void hw_set_dac(int i,int r,int g,int b) { (void)i;(void)r;(void)g;(void)b; }
#include "../drivers/dos/planar16.h"
int main(void) {
    assert(test_display.enable(0,0,0)==0);
    for(unsigned i=0;i<256;++i)spread[i]=spread_of(i&15u);
    for(unsigned i=0;i<PLANAR_W*PLANAR_H;++i)surf.bits[i]=(uint8_t)(i*17u+i/PLANAR_W);
    memset(direct_data,0xa5,sizeof direct_data);memset(remote_data,0xa5,sizeof remote_data);
    const int rects[][4]={{0,0,PLANAR_W,PLANAR_H},{3,1,17,4},{-5,-3,13,8},
                          {PLANAR_W-11,PLANAR_H-3,PLANAR_W+9,PLANAR_H+4},
                          {40,6,40,6}};
    for(unsigned i=0;i<sizeof rects/sizeof rects[0];++i){
        memset(direct_data,0xa5,sizeof direct_data);memset(remote_data,0xa5,sizeof remote_data);
        vram=(uint8_t *)direct_data; assert(convert(rects[i][0],rects[i][1],rects[i][2],rects[i][3]));
        vram=NULL;assert(convert(rects[i][0],rects[i][1],rects[i][2],rects[i][3]));
        assert(!memcmp(direct_data,remote_data,sizeof direct_data));
    }
    remote=true;unavailable=true;assert(test_display.enable(0,0,0)==-1);
    unavailable=false;assert(test_display.enable(0,0,0)==0);
    assert(mode==PLANAR_MODE && packets>0);
    test_display.disable();free(surf.bits);
    printf("planar remote %dx%d: PASS\n",PLANAR_W,PLANAR_H);
    return 0;
}
