/* What vga.c lends here: vga_lend_room bytes of nobody's memory, or none */
#pragma once
#include "vga.h"
#if VGA_LENDS
void *xlat_test_near(size_t size);
static uint32_t vga_lend_room;
static unsigned vga_lends;
static uint8_t *vga_lend_place;
uint32_t vga_lent_accesses;
volatile bool vga_lent_look;
uint32_t vga_can_lend(void) { return vga_lend_room ? 0x40000u - vga_lend_room : 0; }
uint8_t *vga_lend(uint8_t *copy, uint32_t *size)
{
    (void)copy;
    if (!vga_lend_place) vga_lend_place = xlat_test_near(VGA_LENT_BYTES);
    memset(vga_lend_place, 0xDE, VGA_LENT_BYTES);
    vga_lends++;
    return (*size = vga_lend_room) ? vga_lend_place : NULL;
}
void vga_take_back(void) { memset(vga_lend_place, 0xDE, VGA_LENT_BYTES); }
#endif
