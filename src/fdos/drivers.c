/* What programs see of the built-in drivers: headers in the chain of devices,
 * and entries that lead to the native code (drivers.h). */
#include "hdrs.h"
#include "bios/bios.h"
#include "../mem.h"
#include "drivers.h"

#define NEXT_OF_NUL (offsetof(struct lol, nul_dev) + offsetof(struct dhdr, dh_next))

static uint32_t at(uint16_t off) { return ((uint32_t)DRIVERS_SEG << 4) + off; }

/* CALL (0x9A) or JMP (0xEA) FAR to the native stub */
static uint32_t to_stub(uint32_t to, uint8_t opcode, uint8_t id)
{
    pstore8(to, opcode);
    pstore16(to + 1u, NATIVE_BIOS_STUB_OFF_FOR(id));
    pstore16(to + 3u, NATIVE_BIOS_STUB_SEG);
    return to + 5u;
}

static void device(uint16_t off, uint16_t attr, uint16_t entry, uint8_t id, const char *name)
{
    static const uint8_t strategy[] = {
        0x2E, 0x89, 0x1E, DRIVERS_REQUEST, 0,           /* MOV CS:[REQUEST],BX */
        0x2E, 0x8C, 0x06, DRIVERS_REQUEST + 2, 0,       /* MOV CS:[REQUEST+2],ES */
        0xCB                                            /* RETF */
    };
    const uint32_t nul = ((uint32_t)FP_SEG(x86_FIXED_DATA) << 4) + FP_OFF(x86_FIXED_DATA) + NEXT_OF_NUL;
    guest_write_block(at(DRIVERS_STRATEGY), strategy, sizeof(strategy));
    pstore8(at(entry), 0x9C);                           /* PUSHF, CALL FAR, RETF */
    pstore8(to_stub(at(entry) + 1u, 0x9A, id), 0xCB);

    pstore32(at(off), pload32(nul));
    pstore16(at(off) + 4u, attr);
    pstore16(at(off) + 6u, DRIVERS_STRATEGY);
    pstore16(at(off) + 8u, entry);
    guest_write_block(at(off) + 10u, name, 8);
    pstore32(nul, (uint32_t)DRIVERS_SEG << 16 | off);
}

void drivers_install(void)
{
    guest_fill_block(at(0), 0, DRIVERS_END);
#if EMULATE_LTEMS
    if (emm_start()) {
        handlers[0x67] = emm_67h;
        handlers[DRIVERS_INT_EMM] = emm_request;
        handlers[DRIVERS_INT_RETURN] = emm_return;
        device(DRIVERS_EMM, 0xC000, DRIVERS_EMM_ENTRY, DRIVERS_INT_EMM, "EMMXXXX0");
        to_stub(at(DRIVERS_INT67), 0xEA, 0x67);
        pstore8(at(DRIVERS_EMM_RETURN), 0x9C);
        to_stub(at(DRIVERS_EMM_RETURN) + 1u, 0x9A, DRIVERS_INT_RETURN);
        pstore32(0x67u * 4u, (uint32_t)DRIVERS_SEG << 16 | DRIVERS_INT67);
    }
#endif
    const unsigned drives = cdrom_count();
    if (drives) {
        handlers[DRIVERS_INT_CD] = cdrom_request;
        device(DRIVERS_CD, 0xC800, DRIVERS_CD_ENTRY, DRIVERS_INT_CD, "MSCD001 ");
        pstore8(at(DRIVERS_CD) + 21u, (uint8_t)drives);
    }
}
