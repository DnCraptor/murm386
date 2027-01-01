/*
 * Expanded memory manager, LIM EMS 4.0, for the 2 MB board that builds with EMM
 * emulate (ems.h). It takes the place of LTEMM.EXE, which still works: a driver
 * loaded later takes INT 67h, and nobody has pages of this one then.
 *
 * The board has four windows of 16 KB in D0000-DFFFF and no way to switch one
 * off: a page that a program unmaps stays visible until the next is mapped.
 */
#include "hdrs.h"
#include "bios/bios.h"
#include "../mem.h"
#include "../ems.h"
#include "drivers.h"

#if EMULATE_LTEMS

#define PAGES       128u
#define HANDLES     64u
#define WINDOWS     4u
#define PAGE_SIZE   0x4000u
#define NO_PAGE     0xFFu
#define NOBODY      0xFFu
#define FRAME_SEG   ((uint16_t)(EMS_START >> 4))

enum {
    DONE = 0x00, NO_HANDLE = 0x83, NO_FUNCTION = 0x84, HANDLES_USED = 0x85, MAP_SAVED = 0x86,
    MORE_THAN_ALL = 0x87, MORE_THAN_FREE = 0x88, ZERO_PAGES = 0x89, BAD_LOGICAL = 0x8A,
    BAD_PHYSICAL = 0x8B, ALREADY_SAVED = 0x8D, NOT_SAVED = 0x8E, BAD_SUBFUNCTION = 0x8F,
    NOT_VOLATILE = 0x91, OVERLAPS = 0x92, TOO_LONG_FOR_HANDLE = 0x93, BAD_OFFSET = 0x95,
    OVER_1M = 0x96, SWAP_OVERLAPS = 0x97, BAD_TYPE = 0x98, NO_REGISTERS = 0x9C,
    NAME_NOT_FOUND = 0xA0, NAME_USED = 0xA1, WRAPS_1M = 0xA2, BAD_MAP = 0xA3, DENIED = 0xA4,
};

static struct {
    uint8_t owner[PAGES];           /* a handle or NOBODY */
    uint8_t logical[PAGES];
    uint8_t map[WINDOWS];           /* the page in each window or NO_PAGE */
    struct {
        uint8_t used, saved;
        uint8_t map[WINDOWS];
        char name[8];
    } handle[HANDLES];
    uint16_t map_off, map_seg;      /* AH=5Bh */
} emm;

static uint32_t at(uint16_t seg, uint16_t off) { return ((uint32_t)seg << 4) + off; }

static unsigned pages_of(unsigned handle)
{
    unsigned n = 0;
    for (unsigned i = 0; i < PAGES; ++i) n += emm.owner[i] == handle;
    return n;
}

static unsigned handles_used(void)
{
    unsigned n = 0;
    for (unsigned i = 0; i < HANDLES; ++i) n += emm.handle[i].used;
    return n;
}

static bool is_handle(uint16_t handle) { return handle < HANDLES && emm.handle[handle].used; }

static unsigned find_page(unsigned handle, unsigned logical)
{
    for (unsigned i = 0; i < PAGES; ++i)
        if (emm.owner[i] == handle && emm.logical[i] == logical) return i;
    return NO_PAGE;
}

static void set_window(unsigned window, uint8_t page)
{
    emm.map[window] = page;
    if (page != NO_PAGE) ems_pages[window] = page;
}

/* A map in the memory of a program is WINDOWS bytes */
static uint8_t check_map(uint32_t from)
{
    for (unsigned i = 0; i < WINDOWS; ++i) {
        const uint8_t page = pload8(from + i);
        if (page != NO_PAGE && page >= PAGES) return BAD_MAP;
    }
    return DONE;
}

static uint8_t load_map(uint32_t from)
{
    uint8_t map[WINDOWS];
    if (check_map(from)) return BAD_MAP;
    guest_read_block(from, map, sizeof(map));       /* it may lie in a window */
    for (unsigned i = 0; i < WINDOWS; ++i) set_window(i, map[i]);
    return DONE;
}

static void store_map(uint32_t to)
{
    uint8_t map[WINDOWS];
    memcpy(map, emm.map, sizeof(map));
    guest_write_block(to, map, sizeof(map));
}

static uint8_t map_page(unsigned handle, uint16_t logical, unsigned window)
{
    if (window >= WINDOWS) return BAD_PHYSICAL;
    if (logical == 0xFFFFu) {
        set_window(window, NO_PAGE);
        return DONE;
    }
    const unsigned page = find_page(handle, logical);
    if (page == NO_PAGE) return BAD_LOGICAL;
    set_window(window, (uint8_t)page);
    return DONE;
}

static unsigned window_of_segment(uint16_t seg)
{
    const uint16_t off = (uint16_t)(seg - FRAME_SEG);
    return off % (PAGE_SIZE >> 4) ? WINDOWS : off / (PAGE_SIZE >> 4);
}

/* COUNT pairs of logical page and window, or (by_segment) its segment */
static uint8_t map_list(unsigned handle, uint32_t list, unsigned count, bool by_segment)
{
    for (unsigned i = 0; i < count; ++i, list += 4u) {
        const uint16_t to = pload16(list + 2u);
        const uint8_t status = map_page(handle, pload16(list), by_segment ? window_of_segment(to) : to);
        if (status) return status;
    }
    return DONE;
}

static uint8_t resize(unsigned handle, unsigned want)
{
    const unsigned have = pages_of(handle);
    if (want > PAGES) return MORE_THAN_ALL;
    if (want > have && want - have > pages_of(NOBODY)) return MORE_THAN_FREE;
    for (unsigned i = 0, next = have; i < PAGES; ++i) {
        if (emm.owner[i] == handle && emm.logical[i] >= want) {
            emm.owner[i] = NOBODY;
            for (unsigned w = 0; w < WINDOWS; ++w)
                if (emm.map[w] == i) emm.map[w] = NO_PAGE;
        } else if (emm.owner[i] == NOBODY && next < want) {
            emm.owner[i] = (uint8_t)handle;
            emm.logical[i] = (uint8_t)next++;
        }
    }
    return DONE;
}

static uint8_t allocate(uint16_t pages, uint16_t *handle)
{
    for (unsigned i = 1; i < HANDLES; ++i) {
        if (emm.handle[i].used) continue;
        const uint8_t status = resize(i, pages);
        if (status) return status;
        memset(&emm.handle[i], 0, sizeof(emm.handle[i]));
        emm.handle[i].used = 1;
        *handle = (uint16_t)i;
        return DONE;
    }
    return HANDLES_USED;
}

static unsigned find_name(const char *name)
{
    static const char none[8];
    if (memcmp(name, none, 8))
        for (unsigned i = 0; i < HANDLES; ++i)
            if (emm.handle[i].used && !memcmp(emm.handle[i].name, name, 8)) return i;
    return HANDLES;
}

/* ---- AH=57h: move and exchange ------------------------------------------- */

struct region {
    bool expanded;
    uint8_t handle;
    uint32_t at;                    /* linear, or in the pages of the handle */
};

static uint8_t read_region(uint32_t from, uint32_t length, struct region *r)
{
    const uint8_t type = pload8(from);
    const uint16_t handle = pload16(from + 1u), off = pload16(from + 3u), seg = pload16(from + 5u);
    if (type > 1) return BAD_TYPE;
    r->expanded = type != 0;
    if (!type) {
        r->at = at(seg, off);
        return r->at + length > 0x100000u ? WRAPS_1M : DONE;
    }
    if (!is_handle(handle)) return NO_HANDLE;
    r->handle = (uint8_t)handle;
    if (off >= PAGE_SIZE) return BAD_OFFSET;
    if (seg >= pages_of(handle)) return BAD_LOGICAL;
    r->at = (uint32_t)seg * PAGE_SIZE + off;
    return r->at + length > pages_of(handle) * PAGE_SIZE ? TOO_LONG_FOR_HANDLE : DONE;
}

/* Where a byte of a region can be reached: a page through `window`, which is
 * ours meanwhile, `map` holds what the windows show the program. *n: the rest
 * of the page. */
static uint32_t reach(const struct region *r, uint32_t offset, unsigned window,
                      const uint8_t *map, uint32_t *n)
{
    const uint32_t from = r->at + offset, left = PAGE_SIZE - from % PAGE_SIZE;
    if (left < *n) *n = left;
    if (r->expanded)
        ems_pages[window] = (uint8_t)find_page(r->handle, from / PAGE_SIZE);
    else if (EMS_WINDOW(from))
        ems_pages[window] = map[(from - EMS_START) / PAGE_SIZE];
    else
        return from;
    return EMS_START + window * PAGE_SIZE + from % PAGE_SIZE;
}

static uint8_t move(uint32_t list, bool exchange)
{
    const uint32_t length = pload32(list);
    struct region from, to;
    uint8_t status;
    if (length > 0x100000u) return OVER_1M;
    if ((status = read_region(list + 4u, length, &from)) != DONE ||
        (status = read_region(list + 11u, length, &to)) != DONE)
        return status;
    const bool overlap = from.expanded == to.expanded && (!from.expanded || from.handle == to.handle) &&
                         from.at < to.at + length && to.at < from.at + length;
    if (overlap && exchange) return SWAP_OVERLAPS;
    const bool down = overlap && from.at < to.at;       /* from the end */

    uint8_t map[WINDOWS], a[256], b[256];
    memcpy(map, ems_pages, sizeof(map));
    for (uint32_t done = 0; done < length; ) {
        uint32_t n = length - done, offset;
        if (n > sizeof(a)) n = sizeof(a);
        if (down) {
            /* Up to the start of a page of either */
            const uint32_t end = length - done;
            const uint32_t x = (from.at + end - 1u) % PAGE_SIZE + 1u, y = (to.at + end - 1u) % PAGE_SIZE + 1u;
            if (n > x) n = x;
            if (n > y) n = y;
            offset = end - n;
        } else {
            offset = done;
        }
        const uint32_t source = reach(&from, offset, 0, map, &n);
        const uint32_t target = reach(&to, offset, 1, map, &n);
        guest_read_block(source, a, n);
        if (exchange) {
            guest_read_block(target, b, n);
            guest_write_block(source, b, n);
        }
        guest_write_block(target, a, n);
        done += n;
    }
    memcpy(ems_pages, map, sizeof(map));
    return overlap ? OVERLAPS : DONE;
}

/* ---- AH=55h, 56h: map and jump, map and call ------------------------------ */

static uint8_t jump(CPU *cpu, bool call)
{
    const uint32_t list = at(CPU_DS, CPU_SI);
    const uint8_t subfunction = CPU_AL;
    if (call && subfunction == 2) {
        CPU_BX = 12u;                                   /* bytes of the stack */
        return DONE;
    }
    if (subfunction > 1) return BAD_SUBFUNCTION;
    if (!is_handle(CPU_DX)) return NO_HANDLE;
    const uint16_t off = pload16(list), seg = pload16(list + 2u);
    const unsigned count = pload8(list + 4u);
    const uint32_t entries = at(pload16(list + 7u), pload16(list + 5u));
    if (!call) {
        const uint8_t status = map_list(CPU_DX, entries, count, subfunction);
        if (status) return status;
        pstore16(stk_lin(CPU_SS, CPU_SP, 0), off);
        pstore16(stk_lin(CPU_SS, CPU_SP, 2), seg);
        return DONE;
    }
    /* The map after the call is worked out now: the lists may be gone then */
    const unsigned old_count = pload8(list + 9u);
    const uint32_t old_entries = at(pload16(list + 12u), pload16(list + 10u));
    uint8_t before[WINDOWS], after[WINDOWS], pages[WINDOWS];
    memcpy(before, emm.map, sizeof(before));
    memcpy(pages, ems_pages, sizeof(pages));
    /* From the new map on, as the two lists follow each other */
    uint8_t status = map_list(CPU_DX, entries, count, subfunction);
    uint8_t during[WINDOWS];
    memcpy(during, emm.map, sizeof(during));
    if (!status) {
        for (unsigned i = 0; i < WINDOWS; ++i) ems_pages[i] = pages[i];     /* the lists as they were */
        status = map_list(CPU_DX, old_entries, old_count, subfunction);
    }
    memcpy(after, emm.map, sizeof(after));
    memcpy(ems_pages, pages, sizeof(pages));
    for (unsigned i = 0; i < WINDOWS; ++i) set_window(i, status ? before[i] : during[i]);
    if (status) return status;

    /* Below the frame of this INT: the map, the way back, the frame that starts the program */
    const uint16_t sp = (uint16_t)(CPU_SP - 14u), flags = pload16(stk_lin(CPU_SS, CPU_SP, 4));
    for (unsigned i = 0; i < WINDOWS; ++i) pstore8(stk_lin(CPU_SS, sp, 10 + (int)i), after[i]);
    pstore16(stk_lin(CPU_SS, sp, 8), DRIVERS_SEG);
    pstore16(stk_lin(CPU_SS, sp, 6), DRIVERS_EMM_RETURN);
    pstore16(stk_lin(CPU_SS, sp, 4), flags);
    pstore16(stk_lin(CPU_SS, sp, 2), seg);
    pstore16(stk_lin(CPU_SS, sp, 0), off);
    CPU_SP = sp;
    return DONE;
}

bool emm_return(CPU *cpu)
{
    /* The frame of our own call, then what jump() left */
    for (unsigned i = 0; i < WINDOWS; ++i) set_window(i, pload8(stk_lin(CPU_SS, CPU_SP, 6 + (int)i)));
    CPU_SP = (uint16_t)(CPU_SP + 6u + WINDOWS);
    CPU_AH = DONE;
    return true;
}

/* ---- INT 67h ------------------------------------------------------------- */

static uint8_t partial_map(CPU *cpu)
{
    const uint32_t from = at(CPU_DS, CPU_SI), to = at(CPU_ES, CPU_DI);
    switch (CPU_AL) {
    case 0: {
        const unsigned count = pload16(from);
        if (count > WINDOWS) return BAD_MAP;
        pstore8(to, (uint8_t)count);
        for (unsigned i = 0; i < count; ++i) {
            const unsigned window = window_of_segment(pload16(from + 2u + 2u * i));
            if (window >= WINDOWS) return BAD_PHYSICAL;
            pstore8(to + 1u + 2u * i, (uint8_t)window);
            pstore8(to + 2u + 2u * i, emm.map[window]);
        }
        return DONE;
    }
    case 1: {
        const unsigned count = pload8(from);
        uint8_t entry[2u * WINDOWS];
        if (count > WINDOWS) return BAD_MAP;
        guest_read_block(from + 1u, entry, 2u * count);
        for (unsigned i = 0; i < count; ++i)
            if (entry[2u * i] >= WINDOWS || (entry[2u * i + 1u] != NO_PAGE && entry[2u * i + 1u] >= PAGES))
                return BAD_MAP;
        for (unsigned i = 0; i < count; ++i) set_window(entry[2u * i], entry[2u * i + 1u]);
        return DONE;
    }
    case 2:
        if (CPU_BX > WINDOWS) return BAD_PHYSICAL;
        CPU_AL = (uint8_t)(1u + 2u * CPU_BX);
        return DONE;
    default:
        return BAD_SUBFUNCTION;
    }
}

static uint8_t names(CPU *cpu)
{
    char name[8];
    if (CPU_AH == 0x53) {
        if (CPU_AL > 1) return BAD_SUBFUNCTION;
        if (!is_handle(CPU_DX)) return NO_HANDLE;
        if (!CPU_AL) {
            guest_write_block(at(CPU_ES, CPU_DI), emm.handle[CPU_DX].name, 8);
            return DONE;
        }
        guest_read_block(at(CPU_DS, CPU_SI), name, 8);
        const unsigned found = find_name(name);
        if (found < HANDLES && found != CPU_DX) return NAME_USED;
        memcpy(emm.handle[CPU_DX].name, name, 8);
        return DONE;
    }
    switch (CPU_AL) {
    case 0: {
        uint32_t to = at(CPU_ES, CPU_DI);
        for (unsigned i = 0; i < HANDLES; ++i) {
            if (!emm.handle[i].used) continue;
            pstore16(to, (uint16_t)i);
            guest_write_block(to + 2u, emm.handle[i].name, 8);
            to += 10u;
        }
        CPU_AL = (uint8_t)handles_used();
        return DONE;
    }
    case 1: {
        guest_read_block(at(CPU_DS, CPU_SI), name, 8);
        const unsigned found = find_name(name);
        if (found >= HANDLES) return NAME_NOT_FOUND;
        CPU_DX = (uint16_t)found;
        return DONE;
    }
    case 2:
        CPU_BX = HANDLES;
        return DONE;
    default:
        return BAD_SUBFUNCTION;
    }
}

static uint8_t registers(CPU *cpu)
{
    switch (CPU_AL) {
    case 0:
        CPU_BL = 0;
        SET_ES(emm.map_seg);
        CPU_DI = emm.map_off;
        if (emm.map_seg | emm.map_off) store_map(at(emm.map_seg, emm.map_off));
        return DONE;
    case 1:
        if (CPU_BL) return NO_REGISTERS;
        if (CPU_ES | CPU_DI) {
            const uint8_t status = load_map(at(CPU_ES, CPU_DI));
            if (status) return status;
        }
        emm.map_seg = CPU_ES;
        emm.map_off = CPU_DI;
        return DONE;
    case 2:
        CPU_DX = WINDOWS;
        return DONE;
    case 3: case 5:
        CPU_BL = 0;                         /* there are no more */
        return DONE;
    case 4: case 6: case 7: case 8:
        return CPU_BL ? NO_REGISTERS : DONE;
    default:
        return BAD_SUBFUNCTION;
    }
}

static uint8_t call(CPU *cpu)
{
    const uint16_t handle = CPU_DX;
    uint8_t status;
    switch (CPU_AH) {
    case 0x40:
        return DONE;
    case 0x41:
        CPU_BX = FRAME_SEG;
        return DONE;
    case 0x42:
        CPU_BX = (uint16_t)pages_of(NOBODY);
        CPU_DX = PAGES;
        return DONE;
    case 0x43:
        if (!CPU_BX) return ZERO_PAGES;
        /* fall through */
    case 0x5A: {
        uint16_t got;
        if (CPU_AH == 0x5A && CPU_AL > 1) return BAD_SUBFUNCTION;
        if ((status = allocate(CPU_BX, &got)) == DONE) CPU_DX = got;
        return status;
    }
    case 0x44:
        return is_handle(handle) ? map_page(handle, CPU_BX, CPU_AL) : NO_HANDLE;
    case 0x45:
        if (!is_handle(handle)) return NO_HANDLE;
        if (emm.handle[handle].saved) return MAP_SAVED;
        resize(handle, 0);
        if (handle) emm.handle[handle].used = 0;        /* 0 is always there */
        memset(emm.handle[handle].name, 0, 8);
        return DONE;
    case 0x46:
        CPU_AL = 0x40;
        return DONE;
    case 0x47:
        if (!is_handle(handle)) return NO_HANDLE;
        if (emm.handle[handle].saved) return ALREADY_SAVED;
        memcpy(emm.handle[handle].map, emm.map, WINDOWS);
        emm.handle[handle].saved = 1;
        return DONE;
    case 0x48:
        if (!is_handle(handle)) return NO_HANDLE;
        if (!emm.handle[handle].saved) return NOT_SAVED;
        for (unsigned i = 0; i < WINDOWS; ++i) set_window(i, emm.handle[handle].map[i]);
        emm.handle[handle].saved = 0;
        return DONE;
    case 0x4B:
        CPU_BX = (uint16_t)handles_used();
        return DONE;
    case 0x4C:
        if (!is_handle(handle)) return NO_HANDLE;
        CPU_BX = (uint16_t)pages_of(handle);
        return DONE;
    case 0x4D: {
        uint32_t to = at(CPU_ES, CPU_DI);
        for (unsigned i = 0; i < HANDLES; ++i) {
            if (!emm.handle[i].used) continue;
            pstore16(to, (uint16_t)i);
            pstore16(to + 2u, (uint16_t)pages_of(i));
            to += 4u;
        }
        CPU_BX = (uint16_t)handles_used();
        return DONE;
    }
    case 0x4E:
        switch (CPU_AL) {
        case 0:
            store_map(at(CPU_ES, CPU_DI));
            return DONE;
        case 1:
            return load_map(at(CPU_DS, CPU_SI));
        case 2:
            if ((status = check_map(at(CPU_DS, CPU_SI))) != DONE) return status;
            {
                uint8_t map[WINDOWS];
                guest_read_block(at(CPU_DS, CPU_SI), map, sizeof(map));
                store_map(at(CPU_ES, CPU_DI));
                for (unsigned i = 0; i < WINDOWS; ++i) set_window(i, map[i]);
            }
            return DONE;
        case 3:
            CPU_AL = WINDOWS;
            return DONE;
        default:
            return BAD_SUBFUNCTION;
        }
    case 0x4F:
        return partial_map(cpu);
    case 0x50:
        if (CPU_AL > 1) return BAD_SUBFUNCTION;
        if (!is_handle(handle)) return NO_HANDLE;
        return map_list(handle, at(CPU_DS, CPU_SI), CPU_CX, CPU_AL);
    case 0x51:
        if (!is_handle(handle)) return NO_HANDLE;
        status = resize(handle, CPU_BX);
        CPU_BX = (uint16_t)pages_of(handle);
        return status;
    case 0x52:
        if (CPU_AL == 2) {
            CPU_AL = 0;                                 /* volatile handles only */
            return DONE;
        }
        if (CPU_AL > 2) return BAD_SUBFUNCTION;
        if (!is_handle(handle)) return NO_HANDLE;
        if (CPU_AL == 1) return CPU_BL ? NOT_VOLATILE : DONE;
        CPU_AL = 0;
        return DONE;
    case 0x53: case 0x54:
        return names(cpu);
    case 0x55:
        return jump(cpu, false);
    case 0x56:
        return jump(cpu, true);
    case 0x57:
        if (CPU_AL > 1) return BAD_SUBFUNCTION;
        return move(at(CPU_DS, CPU_SI), CPU_AL);
    case 0x58:
        if (CPU_AL > 1) return BAD_SUBFUNCTION;
        if (!CPU_AL)
            for (unsigned i = 0; i < WINDOWS; ++i) {
                const uint32_t to = at(CPU_ES, CPU_DI) + 4u * i;
                pstore16(to, (uint16_t)(FRAME_SEG + i * (PAGE_SIZE >> 4)));
                pstore16(to + 2u, (uint16_t)i);
            }
        CPU_CX = WINDOWS;
        return DONE;
    case 0x59:
        if (CPU_AL == 1) {
            CPU_BX = (uint16_t)pages_of(NOBODY);
            CPU_DX = PAGES;
            return DONE;
        }
        if (CPU_AL) return BAD_SUBFUNCTION;
        {
            const uint32_t to = at(CPU_ES, CPU_DI);
            pstore16(to, PAGE_SIZE >> 4);
            pstore16(to + 2u, 0);                       /* more sets of registers */
            pstore16(to + 4u, WINDOWS);
            pstore16(to + 6u, 0);
            pstore16(to + 8u, 0);
        }
        return DONE;
    case 0x5B:
        return registers(cpu);
    case 0x5C:
        return DONE;
    case 0x5D:
        return DENIED;
    default:
        return NO_FUNCTION;                             /* DEh among them: no VCPI */
    }
}

bool emm_67h(CPU *cpu)
{
    CPU_AH = call(cpu);
    return true;
}

/* "EMMXXXX0" as a file: programs look whether it is ready (INT 21h AX=4407h) */
bool emm_request(CPU *cpu)
{
    const uint32_t rq = at(pload16(at(DRIVERS_SEG, DRIVERS_REQUEST + 2u)), pload16(at(DRIVERS_SEG, DRIVERS_REQUEST)));
    (void)cpu;
    switch (pload8(rq + 2u)) {
    case C_INIT: case C_OSTAT: case C_OFLUSH: case C_IFLUSH: case C_OPEN: case C_CLOSE:
        pstore16(rq + 3u, S_DONE);
        break;
    default:
        pstore16(rq + 3u, S_ERROR | S_DONE | E_CMD);
    }
    return true;
}

bool emm_start(void)
{
    if (!ems_backing_linear_base) return false;
    memset(&emm, 0, sizeof(emm));
    memset(emm.owner, NOBODY, sizeof(emm.owner));
    memset(emm.map, NO_PAGE, sizeof(emm.map));
    emm.handle[0].used = 1;
    for (unsigned i = 0; i < WINDOWS; ++i) ems_pages[i] = (uint8_t)i;
    return true;
}

#endif /* EMULATE_LTEMS */
