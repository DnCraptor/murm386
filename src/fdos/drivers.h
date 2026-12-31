#pragma once
/* The drivers of the DOS that is built in: the CD-ROM (in place of a driver and
 * of MSCDEX) and, in builds with EMM, the expanded memory manager. */
#include <stdbool.h>
#include <stdint.h>
#include "i386.h"

#ifdef __cplusplus
extern "C" {
#endif

/* What programs see of the drivers lies in the free part of the BIOS between
 * the packet driver (F000:C650) and the native stubs (F000:C700). In a segment
 * of its own: INT 67h has to point to the one with "EMMXXXX0" at offset 10. */
#define DRIVERS_SEG         0xFC69u
#define DRIVERS_EMM         0x00u       /* header; also when there is no EMM */
#define DRIVERS_INT67       0x12u       /* JMP FAR to the native stub */
#define DRIVERS_REQUEST     0x18u       /* the last request, from the strategy */
#define DRIVERS_STRATEGY    0x1Cu
#define DRIVERS_EMM_ENTRY   0x28u
#define DRIVERS_CD_ENTRY    0x30u
#define DRIVERS_EMM_RETURN  0x38u       /* after INT 67h AH=56h */
#define DRIVERS_CD          0x40u       /* header */
#define DRIVERS_END         0x58u

/* Handlers of the entries above. As vectors these are nobody's (pc.c). */
#define DRIVERS_INT_CD      0xF8u
#define DRIVERS_INT_EMM     0xF9u
#define DRIVERS_INT_RETURN  0xFAu

/* Before CONFIG.SYS loads its drivers: they may use the EMM */
void drivers_install(void);

/* The number of CD-ROM drives, and their letters: `first` is the first free */
unsigned cdrom_count(void);
void cdrom_assign(void);
/* INT 2Fh AH=11h and 15h. False: not for us */
bool cdrom_2fh(CPU *cpu);
bool cdrom_request(CPU *cpu);

#if EMULATE_LTEMS
bool emm_start(void);
bool emm_67h(CPU *cpu);
bool emm_request(CPU *cpu);
bool emm_return(CPU *cpu);
#endif

#ifdef __cplusplus
}
#endif
