/* vga.c never lends its memory here */
#pragma once
#include "vga.h"
#if VGA_LENDS
uint32_t vga_lent_accesses;
volatile bool vga_lent_look;
bool vga_can_lend(void) { return false; }
uint8_t *vga_lend(uint8_t *copy) { (void)copy; return NULL; }
void vga_take_back(void) { }
#endif
