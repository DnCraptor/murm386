#ifndef PCSPK_H
#define PCSPK_H

#include <stdint.h>
#include "i8254.h"
typedef struct PCSpkState PCSpkState;
PCSpkState *pcspk_init(PITState *pit);
uint32_t pcspk_ioport_read(void *opaque);
void pcspk_ioport_write(void *opaque, uint32_t val);
void pcspk_xt_ppi_write(PCSpkState *s, uint8_t val);
uint32_t pcspk_xt_port_c(PCSpkState *s, uint8_t switches);
void pcspk_xt_reset(PCSpkState *s);
/* Square-wave phase: -1 or +1 while sounding, 0 while silent. */
int16_t pcspk_sample(PCSpkState *s);

#endif /* PCSPK_H */
