/*
 * murm386 - Creative Music System / Game Blaster: two Philips SAA1099.
 *
 * SPDX-License-Identifier: MIT
 */
#ifndef CMS_H
#define CMS_H

#include <stdint.h>

void cms_reset(void);
/* port: the low four bits of the address. cms_read() returns -1 for a port
 * the card does not answer on. */
void cms_write(unsigned port, uint8_t value);
int cms_read(unsigned port);
/* One stereo sample at SOUND_FREQUENCY, added to *left and *right. */
void cms_sample(int *left, int *right);

#endif /* CMS_H */
