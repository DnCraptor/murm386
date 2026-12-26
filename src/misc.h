#ifndef MISC_H
#define MISC_H

#include <stdbool.h>
#include <stdint.h>

typedef struct U8250 U8250;
U8250 *u8250_init(int irq, void *pic, void (*set_irq)(void *pic, int irq, int level));
uint8_t u8250_reg_read(U8250 *uart, int off);
void u8250_reg_write(U8250 *uart, int off, uint8_t val);
void u8250_update(U8250 *uart);
bool u8250_busy(const U8250 *uart);
void CaptureKeyboardInput();

typedef struct CMOS CMOS;
CMOS *cmos_init(long mem_size, int irq, void *pic, void (*set_irq)(void *pic, int irq, int level));
void cmos_update_irq(CMOS *s);
bool cmos_periodic(const CMOS *s);      /* its interrupt is on */
uint8_t cmos_get(void* cmos, int addr);
uint8_t cmos_ioport_read(CMOS *cmos, int addr);
void cmos_ioport_write(CMOS *cmos, int addr, uint8_t val);

uint8_t cmos_set(void *cmos, int addr, uint8_t val);
void cmos_update_checksum(void *cmos);
void cmos_set_floppy_types(CMOS *c, uint8_t type_a, uint8_t type_b);

/* Native applications share the guest's virtual RTC. Core0 only. */
typedef struct {
    int year, mon, day, hour, min, sec;
} CmosRtcDate;
uint32_t cmos_rtc_snapshot(uint32_t *usec);
int cmos_rtc_get_date(CmosRtcDate *date);
int cmos_rtc_set_date(const CmosRtcDate *date);

/* Shared calendar arithmetic; callers validate civil-date ranges. */
int32_t rtc_days_from_civil(int32_t y, uint32_t m, uint32_t d);
void rtc_civil_from_days(int32_t z, int32_t *py, uint32_t *pm, uint32_t *pd);

/* EMULINK removed - disk operations use INT 13h disk handler instead */

#endif /* MISC_H */
