/*
 * CD-ROM of the DOS: in place of a driver (SSCDROM.SYS and others) and of
 * MSCDEX or SHSUCDX. The images are those of the IDE CD-ROM drives, so a disc
 * that is changed in the disk manager is changed here, too; the drives can still
 * be used through their ports.
 *
 *   the kernel -- INT 2Fh AH=11h, network redirector -- files of the disc
 *   programs   -- INT 2Fh AH=15h, MSCDEX             -- drives, sectors
 *   programs   -- the device MSCD001                 -- requests to a driver
 *
 * ISO 9660 and High Sierra. Names are cut to 8.3, as MSCDEX does. The audio
 * tracks are in ../cdaudio.c; a disc without a list of them has one, of data.
 */
#include "hdrs.h"
#include "bios/bios.h"
#include "../mem.h"
#include "sdcard.h"
#include "drivers.h"
#include "../cdaudio.h"

/* pc.h and disk.h bring stdio.h, which hdrs.h does not get on with */
extern int pc_ata_is_cd_device(int ata_slot);
extern uint32_t pc_cd_sectors(int ata_slot, unsigned *changes, int *raw);
extern int pc_cd_read(int ata_slot, uint32_t lba, int off, void *buf, int len, int raw);
extern uint8_t *disk_sector_buffer(void);

#define UNITS           4u
#define SECTOR          2048u
#define RAW_SECTOR      2352u
#define VOLUME_SECTOR   16u
#define MSCDEX_VERSION  0x0217u
#define NO_DRIVE        0xFFu

enum { ERR_FUNCTION = 1, ERR_FILE = 2, ERR_PATH = 3, ERR_ACCESS = 5, ERR_DRIVE = 15,
       ERR_NO_MORE = 18, ERR_NOT_READY = 21 };

/* A record of a directory */
struct record {
    uint32_t lba, size;
    uint16_t time, date;
    uint8_t attr;
    uint8_t dots;                   /* 1: ".", 2: ".." */
    uint8_t length;                 /* 0: the rest of the sector is empty */
    uint8_t name[11];
};

static struct unit {
    uint8_t slot, drive;
    uint8_t changes;                /* of the medium whose root this is */
    uint8_t reported;               /* ... of which a program was told */
    bool known, high_sierra;
    uint32_t blocks, root, root_size;
    uint32_t head;                  /* where the last read ended */
    /* The directory of the last path */
    char dir[68];
    uint32_t dir_lba, dir_size;
} units[UNITS];
static uint8_t unit_count, unit_letters;

static uint32_t at(uint16_t seg, uint16_t off) { return ((uint32_t)seg << 4) + off; }
static uint32_t le32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
static uint32_t sda(size_t off) { return ((uint32_t)DOS_PSP << 4) + X86_INTERNAL_DATA_OFF + off; }

/* The end of INT 2Fh takes FLAGS from the stack */
static bool finish(CPU *cpu, unsigned error)
{
    const uint32_t flags = stk_lin(CPU_SS, CPU_SP, 4);
    cf = error != 0;
    if (error) CPU_AX = (uint16_t)error;
    pstore8(flags, (uint8_t)((pload8(flags) & 0xFEu) | (error != 0)));
    return true;
}

static struct unit *unit_of(unsigned drive)
{
    for (unsigned i = 0; i < unit_letters; ++i)
        if (units[i].drive == drive) return &units[i];
    return NULL;
}

static uint32_t sectors(const struct unit *u) { return pc_cd_sectors(u->slot, NULL, NULL); }

static bool read_bytes(const struct unit *u, uint32_t lba, uint32_t off, void *to, unsigned n)
{
    return pc_cd_read(u->slot, lba + off / SECTOR, (int)(off % SECTOR), to, (int)n, 0);
}

/* An IRQ that waits gets its turn between the pieces, as with a hard disk */
static void let_irq_in(CPU *cpu)
{
#if XLAT
    extern bool fdos_disk_irq_service(void);
    if (!cpu->intr || !(pload16(stk_lin(CPU_SS, CPU_SP, 4)) & 0x200u)) return;
    const bool old = ifl;
    ifl = 1;
    fdos_disk_irq_service();
    ifl = old;
#else
    (void)cpu;
#endif
}

/* From a byte of a sector on. In pieces of the sectors of the SD card. */
static bool read_guest(CPU *cpu, struct unit *u, uint32_t lba, uint32_t off, uint32_t to, uint32_t n,
                       bool raw)
{
    const uint32_t size = raw ? RAW_SECTOR : SECTOR;
    uint8_t *buf = disk_sector_buffer();
    lba += off / size;
    off %= size;
    while (n) {
        uint32_t part = 512u - off % 512u;
        if (part > size - off) part = size - off;
        if (part > n) part = n;
        sdcard_to_come = raw ? 0 : (uint16_t)((n - part) / 512u);
        const bool ok = pc_cd_read(u->slot, lba, (int)off, buf, (int)part, raw);
        sdcard_to_come = 0;
        if (!ok) return false;
        guest_write_block(to, buf, part);
        to += part;
        n -= part;
        off += part;
        if (off == size) {
            off = 0;
            ++lba;
        }
        if (n) let_irq_in(cpu);
    }
    u->head = lba;
    return true;
}

/* ---- the file system ------------------------------------------------------ */

static unsigned mount(struct unit *u)
{
    unsigned changes = 0;
    uint8_t b[34], type[16];
    if (!pc_cd_sectors(u->slot, &changes, NULL)) {
        u->known = false;
        return ERR_NOT_READY;
    }
    if (u->known && u->changes == (uint8_t)changes) return 0;
    u->known = false;
    u->changes = (uint8_t)changes;
    u->dir[0] = 0;
    for (unsigned i = VOLUME_SECTOR; i < VOLUME_SECTOR + 16u; ++i) {
        if (!read_bytes(u, i, 0, type, sizeof(type))) return ERR_NOT_READY;
        const bool iso = !memcmp(type + 1, "CD001", 5), sierra = !memcmp(type + 9, "CDROM", 5);
        if (!iso && !sierra) return ERR_NOT_READY;
        const uint8_t kind = type[iso ? 0 : 8];
        if (kind == 0xFF) return ERR_NOT_READY;
        if (kind != 1) continue;
        u->high_sierra = !iso;
        if (!read_bytes(u, i, iso ? 80 : 88, b, 4)) return ERR_NOT_READY;
        u->blocks = le32(b);
        if (!read_bytes(u, i, iso ? 156 : 180, b, sizeof(b))) return ERR_NOT_READY;
        u->root = le32(b + 2) + b[1];
        u->root_size = le32(b + 10);
        u->known = true;
        return 0;
    }
    return ERR_NOT_READY;
}

static uint8_t upper(uint8_t c) { return c >= 'a' && c <= 'z' ? (uint8_t)(c - 32) : c; }

/* "NAME.EXT;1", or a part of a path with ? and *, as in a FAT directory */
static void short_name(const uint8_t *from, unsigned n, uint8_t *to)
{
    unsigned i = 0, end = 8;
    memset(to, ' ', 11);
    for (; n && *from != ';'; ++from, --n) {
        if (*from == '.') {
            i = 8;
            end = 11;
        } else if (*from == '*') {
            while (i < end) to[i++] = '?';
        } else if (i < end) {
            to[i++] = upper(*from);
        }
    }
}

/* The record at `pos` of a directory; false: it cannot be read */
static bool read_record(const struct unit *u, uint32_t dir, uint32_t pos, struct record *r)
{
    uint8_t b[33 + 31];
    unsigned n = SECTOR - pos % SECTOR;
    if (n > sizeof(b)) n = sizeof(b);
    memset(b, 0, sizeof(b));
    memset(r, 0, sizeof(*r));
    if (!read_bytes(u, dir, pos, b, n)) return false;
    if (b[0] < 34) return true;
    const uint8_t flags = b[u->high_sierra ? 24 : 25];
    r->length = b[0];
    r->lba = le32(b + 2) + b[1];
    r->size = le32(b + 10);
    r->attr = (flags & 2 ? D_DIR : D_RDONLY) | (flags & 1 ? D_HIDDEN : 0);
    r->date = (uint16_t)((b[18] >= 80 ? b[18] - 80 : 0) << 9 | b[19] << 5 | b[20]);
    r->time = (uint16_t)(b[21] << 11 | b[22] << 5 | b[23] >> 1);
    if (b[32] == 1 && b[33] < 2) {
        r->dots = (uint8_t)(b[33] + 1);
        memset(r->name, ' ', 11);
        memset(r->name, '.', r->dots);
    } else if (flags & 4) {
        r->attr = D_VOLID;                      /* an associated file: nobody finds it */
        r->name[0] = 0;
    } else {
        short_name(b + 33, b[32] < 31 ? b[32] : 31, r->name);
    }
    return true;
}

/* The next record from *pos on that `name` (with ?) and the attributes allow */
static unsigned find(const struct unit *u, uint32_t dir, uint32_t size, uint32_t *pos,
                     const uint8_t *name, uint8_t attr, struct record *r)
{
    while (*pos < size) {
        if (!read_record(u, dir, *pos, r)) return ERR_NOT_READY;
        if (!r->length) {
            *pos = (*pos | (SECTOR - 1u)) + 1u;
            continue;
        }
        *pos += r->length;
        if ((r->attr & D_VOLID) || (r->attr & ~attr & (D_DIR | D_HIDDEN)) || (r->dots && dir == u->root))
            continue;
        unsigned i = 0;
        while (i < 11 && (name[i] == '?' || name[i] == r->name[i])) ++i;
        if (i == 11) return 0;
    }
    return ERR_NO_MORE;
}

/* Splits "X:\DIR\NAME" (or without X:): the directory, and the last part */
static unsigned walk(struct unit *u, const char *path, uint32_t *dir, uint32_t *size, const char **last)
{
    if (path[0] && path[1] == ':') path += 2;
    while (*path == '\\' || *path == '/') ++path;
    const char *tail = path;
    for (const char *p = path; *p; ++p)
        if (*p == '\\' || *p == '/') tail = p + 1;
    *last = tail;
    *dir = u->root;
    *size = u->root_size;
    if (tail == path) return 0;
    const size_t n = (size_t)(tail - path);
    if (n < sizeof(u->dir) && !u->dir[n] && !memcmp(u->dir, path, n)) {
        *dir = u->dir_lba;
        *size = u->dir_size;
        return 0;
    }
    for (const char *p = path; p < tail; ) {
        const char *end = p;
        struct record r;
        uint8_t name[11];
        uint32_t pos = 0;
        while (*end != '\\' && *end != '/') ++end;
        short_name((const uint8_t *)p, (unsigned)(end - p), name);
        do {
            const unsigned error = find(u, *dir, *size, &pos, name, D_DIR | D_HIDDEN, &r);
            if (error) return error == ERR_NO_MORE ? ERR_PATH : error;
        } while (!(r.attr & D_DIR));
        *dir = r.lba;
        *size = r.size;
        p = end + 1;
    }
    if (n < sizeof(u->dir)) {
        memcpy(u->dir, path, n);
        u->dir[n] = 0;
        u->dir_lba = *dir;
        u->dir_size = *size;
    }
    return 0;
}

/* The file or directory of a path. pos (or NULL): behind its record */
static unsigned look_up(struct unit *u, const char *path, struct record *r, uint32_t *dir, uint32_t *pos)
{
    const char *last;
    uint32_t in, size, behind = 0;
    uint8_t name[11];
    unsigned error = mount(u);
    if (!error) error = walk(u, path, &in, &size, &last);
    if (error) return error;
    if (!*last) {
        memset(r, 0, sizeof(*r));
        r->lba = in;
        r->size = size;
        r->attr = D_DIR;
        if (dir) *dir = in;
        if (pos) *pos = 0;
        return 0;
    }
    short_name((const uint8_t *)last, strlen(last), name);
    error = find(u, in, size, &behind, name, D_DIR | D_HIDDEN, r);
    if (dir) *dir = in;
    if (pos) *pos = behind;
    return error == ERR_NO_MORE ? ERR_FILE : error;
}

/* ---- INT 2Fh AH=11h ------------------------------------------------------- */

static void read_path(char *path, uint32_t from)
{
    guest_read_block(from, path, 128);
    path[127] = 0;
}

/* What was found: into the "directory entry" of the DOS data */
static void found(const struct record *r)
{
    uint8_t e[32];
    memset(e, 0, sizeof(e));
    memcpy(e, r->name, 11);
    e[11] = r->attr;
    memcpy(e + 22, &r->time, 2);
    memcpy(e + 24, &r->date, 2);
    memcpy(e + 28, &r->size, 4);
    if (r->attr & D_DIR) memset(e + 28, 0, 4);
    guest_write_block(sda(offsetof(struct dos_data, SearchDir)), e, sizeof(e));
}

/* The 21 bytes of a search: drive, name, attributes, half of the position in
 * the directory (records are even), its first sector */
static unsigned find_first(struct unit *u, const char *path)
{
    const uint32_t dm = sda(offsetof(struct dos_data, sda_tmp_dm));
    const uint8_t attr = pload8(sda(offsetof(struct dos_data, SAttr)));
    const char *last;
    uint32_t dir, size, pos = 0;
    uint8_t name[11];
    struct record r;
    unsigned error = mount(u);
    if (!error) error = walk(u, path, &dir, &size, &last);
    if (error) return error;
    short_name((const uint8_t *)last, strlen(last), name);
    if ((attr & ~(D_RDONLY | D_ARCHIVE)) == D_VOLID) {
        memset(&r, 0, sizeof(r));
        if (!read_bytes(u, VOLUME_SECTOR, u->high_sierra ? 48 : 40, r.name, 11)) return ERR_NOT_READY;
        for (unsigned i = 0; i < 11 && r.name[i] == ' '; ++i)
            if (i == 10) return ERR_NO_MORE;
        r.attr = D_VOLID;
        pos = size;                                         /* there is no second one */
    } else {
        error = find(u, dir, size, &pos, name, attr, &r);
        if (error) return error == ERR_NO_MORE ? ERR_FILE : error;
    }
    pstore8(dm, (uint8_t)(0x80u | u->drive));
    guest_write_block(dm + 1u, name, 11);
    pstore8(dm + 12u, attr);
    pstore16(dm + 13u, (uint16_t)(pos >> 1));
    pstore32(dm + 15u, dir);
    found(&r);
    return 0;
}

static unsigned find_next(void)
{
    const uint32_t dm = sda(offsetof(struct dos_data, sda_tmp_dm));
    struct unit *u = unit_of(pload8(dm) & 0x1Fu);
    const uint8_t attr = pload8(dm + 12u);
    const uint32_t dir = pload32(dm + 15u);
    uint32_t pos = (uint32_t)pload16(dm + 13u) << 1;
    uint8_t name[11];
    struct record r;
    unsigned error = mount(u);
    if (error) return error;
    guest_read_block(dm + 1u, name, 11);
    if (!read_record(u, dir, 0, &r)) return ERR_NO_MORE;      /* "." has the size */
    if (r.dots != 1) return ERR_NO_MORE;                      /* another disc */
    error = find(u, dir, r.size, &pos, name, attr, &r);
    if (error) return error;
    pstore16(dm + 13u, (uint16_t)(pos >> 1));
    found(&r);
    return 0;
}

static unsigned open_file(CPU *cpu, struct unit *u, const char *path, bool extended)
{
    const uint32_t f = at(CPU_ES, CPU_DI);
    struct record r;
    const unsigned error = look_up(u, path, &r, NULL, NULL);
    unsigned mode = pload16(f + offsetof(sft, sft_mode));
    if (extended) {
        const unsigned action = pload16(sda(offsetof(struct dos_data, ext_open_action)));
        mode = pload16(sda(offsetof(struct dos_data, ext_open_mode))) & 0x7Fu;
        if (error == ERR_FILE && (action & 0x10u)) return ERR_ACCESS;
        if (!error && !(action & 0x0Fu)) return 80;         /* it exists */
        if (!error && (action & 0x0Fu) != 1u) return ERR_ACCESS;
    }
    if (error) return error;
    if ((r.attr & D_DIR) || (mode & 3u) == 1u) return ERR_ACCESS;
    /* Read and write: programs ask for that, and then only read */
    pstore16(f + offsetof(sft, sft_mode), (uint16_t)(mode & ~3u));
    pstore8(f + offsetof(sft, sft_attrib), r.attr);
    pstore16(f + offsetof(sft, sft_flags_union), (uint16_t)(SFT_FSHARED | SFT_FCLEAN | u->drive));
    pstore32(f + offsetof(sft, sft_dcb_or_dev), 0);
    pstore16(f + offsetof(sft, sft_time), r.time);
    pstore16(f + offsetof(sft, sft_date), r.date);
    pstore32(f + offsetof(sft, sft_size), r.size);
    pstore32(f + offsetof(sft, sft_posit), 0);
    pstore32(f + offsetof(sft, sft_dirsector), r.lba);
    pstore8(f + offsetof(sft, sft_diridx), u->changes);
    guest_write_block(f + offsetof(sft, sft_name), r.name, 11);
    if (extended) CPU_CX = 1;                               /* opened */
    return 0;
}

static unsigned read_file(CPU *cpu, struct unit *u)
{
    const uint32_t f = at(CPU_ES, CPU_DI), dta = sda(offsetof(struct dos_data, dta));
    const uint32_t size = pload32(f + offsetof(sft, sft_size)), pos = pload32(f + offsetof(sft, sft_posit));
    const uint32_t left = pos < size ? size - pos : 0;
    const uint32_t n = CPU_CX < left ? CPU_CX : left;
    const unsigned error = mount(u);
    if (error) return error;
    if (pload8(f + offsetof(sft, sft_diridx)) != u->changes) return ERR_NOT_READY;    /* another disc */
    if (n) {
        if (!read_guest(cpu, u, pload32(f + offsetof(sft, sft_dirsector)), pos,
                        at(pload16(dta + 2u), pload16(dta)), n, false))
            return ERR_NOT_READY;
        pstore32(f + offsetof(sft, sft_posit), pos + n);
    }
    CPU_CX = (uint16_t)n;
    return 0;
}

static bool redirector(CPU *cpu)
{
    const uint8_t function = CPU_AL;
    const uint32_t esdi = at(CPU_ES, CPU_DI);
    struct unit *u;
    struct record r;
    char path[128];
    unsigned error;

    /* Whose is it? */
    switch (function) {
    case 0x00:
        CPU_AL = 0xFF;                                      /* installed */
        return finish(cpu, 0);
    case 0x06: case 0x07: case 0x08: case 0x09: case 0x0A: case 0x0B: case 0x21: {
        const uint16_t flags = pload16(esdi + offsetof(sft, sft_flags_union));
        u = flags & SFT_FSHARED ? unit_of(flags & SFT_FDMASK) : NULL;
        break;
    }
    case 0x0C:
        u = unit_of((unsigned)(upper(pload8(esdi)) - 'A'));
        break;
    case 0x1C:
        error = pload8(sda(offsetof(struct dos_data, sda_tmp_dm)));
        u = error & 0x80u ? unit_of(error & 0x1Fu) : NULL;
        break;
    case 0x01: case 0x03: case 0x05: case 0x0E: case 0x0F: case 0x11: case 0x13:
    case 0x16: case 0x17: case 0x1B: case 0x2E:
        read_path(path, sda(offsetof(struct dos_data, PriPathBuffer)));
        u = path[1] == ':' ? unit_of((unsigned)(upper((uint8_t)path[0]) - 'A')) : NULL;
        break;
    default:
        return false;
    }
    if (!u) return false;

    switch (function) {
    case 0x05:
        error = look_up(u, path, &r, NULL, NULL);
        if (error == ERR_FILE || (!error && !(r.attr & D_DIR))) error = ERR_PATH;
        break;
    case 0x06: {                                            /* close */
        const uint16_t count = pload16(esdi);
        if (count) pstore16(esdi, (uint16_t)(count - 1u));
        error = 0;
        break;
    }
    case 0x07: case 0x0A: case 0x0B:                        /* flush, lock, unlock */
        error = 0;
        break;
    case 0x08:
        error = read_file(cpu, u);
        break;
    case 0x0C: {
        uint32_t spc = 1, total;
        if ((error = mount(u)) != 0) break;
        for (total = u->blocks; total > 0xFFFEu; total >>= 1) spc <<= 1;
        CPU_AX = (uint16_t)spc;
        CPU_BX = (uint16_t)total;
        CPU_CX = SECTOR;
        CPU_DX = 0;
        error = 0;
        break;
    }
    case 0x0F:
        if ((error = look_up(u, path, &r, NULL, NULL)) != 0) break;
        CPU_AX = r.attr;
        CPU_BX = (uint16_t)(r.size >> 16);
        CPU_DI = (uint16_t)r.size;
        CPU_CX = r.time;
        CPU_DX = r.date;
        break;
    case 0x16: case 0x2E:
        error = open_file(cpu, u, path, function == 0x2E);
        break;
    case 0x1B:
        error = find_first(u, path);
        break;
    case 0x1C:
        error = find_next();
        break;
    case 0x21: {                                            /* seek from the end */
        const uint32_t pos = pload32(esdi + offsetof(sft, sft_size)) + ((uint32_t)CPU_CX << 16 | CPU_DX);
        CPU_AX = (uint16_t)pos;
        CPU_DX = (uint16_t)(pos >> 16);
        error = 0;
        break;
    }
    default:                                                /* all that writes */
        error = ERR_ACCESS;
    }
    return finish(cpu, error);
}

/* ---- requests to the driver ------------------------------------------------ */

static uint32_t red_book(uint32_t lba)
{
    lba += 150;
    return lba / (75u * 60u) << 16 | lba / 75u % 60u << 8 | lba % 75u;
}

static uint32_t from_red_book(uint32_t t)
{
    return ((t >> 16 & 0xFFu) * 60u + (t >> 8 & 0xFFu)) * 75u + (t & 0xFFu) - 150u;
}

/* Where the music is, if it plays */
static void play_head(struct unit *u)
{
    uint32_t from, until;
    if (cdaudio_status(u->slot, &from, &until) || cdaudio_busy(u->slot)) u->head = from;
}

/* For each of the four outputs: the channel of the disc, the volume */
static uint8_t channels[8] = { 0, 255, 1, 255, 2, 255, 3, 255 };

static uint16_t ioctl_output(struct unit *u, uint32_t from)
{
    /* The disc is changed in the disk manager, so: eject, lock and tray are done */
    switch (pload8(from)) {
    case 0: case 2:                                         /* eject, reset */
        if (cdaudio_busy(u->slot)) cdaudio_stop();
        cdaudio_stop();
        return S_DONE;
    case 1: case 5:
        return S_DONE;
    case 3: {
        guest_read_block(from + 1u, channels, sizeof(channels));
        const uint8_t input[2] = { channels[0], channels[2] }, volume[2] = { channels[1], channels[3] };
        cdaudio_channels(input, volume);
        return S_DONE;
    }
    default:
        return S_ERROR | S_DONE | E_CMD;
    }
}

static uint16_t ioctl_input(struct unit *u, uint32_t to)
{
    unsigned changes = 0;
    int raw = 0;
    const uint32_t size = pc_cd_sectors(u->slot, &changes, &raw);
    const uint8_t code = pload8(to);
    unsigned first = 1, tracks = cdaudio_tracks(u->slot, &first);
    const uint32_t end = tracks ? cdaudio_leadout(u->slot) : size;
    if (!tracks) tracks = 1;
    /* These are about the disc */
    if (!size && (code == 8 || (code >= 10 && code <= 12))) return S_ERROR | S_DONE | E_NOTRDY;
    switch (code) {
    case 0:                                                 /* the device header */
        pstore32(to + 1u, (uint32_t)DRIVERS_SEG << 16 | DRIVERS_CD);
        break;
    case 1:                                                 /* the head */
        if (pload8(to + 1u) > 1) return S_ERROR | S_DONE | E_CMD;
        play_head(u);
        pstore32(to + 2u, pload8(to + 1u) ? red_book(u->head) : u->head);
        break;
    case 4:                                                 /* channels, volumes */
        guest_write_block(to + 1u, channels, sizeof(channels));
        break;
    case 6:                                                 /* unlocked, both ways to address */
        pstore32(to + 1u, 0x202u | (raw ? 4u : 0) | (cdaudio_present() ? 0x110u : 0) | (size ? 0 : 0x800u));
        break;
    case 7:
        pstore16(to + 2u, pload8(to + 1u) ? RAW_SECTOR : SECTOR);
        break;
    case 8:
        pstore32(to + 1u, end);
        break;
    case 9:                                                 /* another disc? */
        pstore8(to + 1u, size && u->reported == (uint8_t)changes ? 1 : 0xFF);
        if (size) u->reported = (uint8_t)changes;
        break;
    case 10:                                                /* tracks, the end */
        pstore8(to + 1u, (uint8_t)first);
        pstore8(to + 2u, (uint8_t)(first + tracks - 1u));
        pstore32(to + 3u, red_book(end));
        break;
    case 11: {
        uint32_t lba = 0;
        uint8_t control = 0x41;                             /* data */
        if (!cdaudio_track(u->slot, pload8(to + 1u), &lba, &control) &&
            (cdaudio_tracks(u->slot, NULL) || pload8(to + 1u) != 1))
            return S_ERROR | S_DONE | 0x08u;                /* no such sector */
        pstore32(to + 2u, red_book(lba));
        pstore8(to + 6u, control);
        break;
    }
    case 12: {
        struct cdaudio_place p = { 0, 0, 1, 1, 0x41 };
        play_head(u);
        cdaudio_find(u->slot, u->head, &p);
        const uint32_t m = red_book(u->head);
        const uint32_t in = p.index ? u->head - p.start : p.start - u->head;
        const uint32_t t = in / (75u * 60u) << 16 | in / 75u % 60u << 8 | in % 75u;
        const uint8_t q[10] = { p.control, (uint8_t)(p.track / 10u << 4 | p.track % 10u), p.index, (uint8_t)(t >> 16), (uint8_t)(t >> 8), (uint8_t)t, 0,
                                (uint8_t)(m >> 16), (uint8_t)(m >> 8), (uint8_t)m };
        guest_write_block(to + 1u, q, sizeof(q));
        break;
    }
    case 15: {                                              /* paused? from, to */
        uint32_t from, until;
        pstore16(to + 1u, cdaudio_status(u->slot, &from, &until));
        pstore32(to + 3u, until ? red_book(from) : 0);
        pstore32(to + 7u, until ? red_book(until) : 0);
        break;
    }
    default:
        return S_ERROR | S_DONE | E_CMD;
    }
    return S_DONE;
}

static uint16_t request_to(CPU *cpu, struct unit *u, uint32_t rq)
{
    const uint32_t to = at(pload16(rq + 16u), pload16(rq + 14u));
    int raw = 0;
    const uint32_t size = pc_cd_sectors(u->slot, NULL, &raw);
    switch (pload8(rq + 2u)) {
    case C_IOCTLIN:
        return ioctl_input(u, to);
    case 12:                                                /* IOCTL output */
        return ioctl_output(u, to);
    case C_IFLUSH: case C_OFLUSH: case C_OPEN: case C_CLOSE:
        return S_DONE;
    case 133:                                               /* stop audio */
        cdaudio_stop();
        return S_DONE;
    case 128: case 130: case 131: {                         /* read, prefetch, seek */
        uint32_t lba = pload32(rq + 20u), n = pload16(rq + 18u);
        const bool all = pload8(rq + 24u) != 0, reads = pload8(rq + 2u) == 128;
        if (!size) return S_ERROR | S_DONE | E_NOTRDY;
        if (pload8(rq + 13u) == 1) lba = from_red_book(lba);
        if (lba >= size || (reads && n > size - lba)) return S_ERROR | S_DONE | 0x08u;
        if (!reads) {
            u->head = lba;
            return S_DONE;
        }
        if (all && !raw) return S_ERROR | S_DONE | E_CMD;
        return read_guest(cpu, u, lba, 0, to, n * (all ? RAW_SECTOR : SECTOR), all) ?
               S_DONE : S_ERROR | S_DONE | 0x0Bu;
    }
    case 132: {                                             /* play */
        uint32_t lba = pload32(rq + 14u);
        if (!size) return S_ERROR | S_DONE | E_NOTRDY;
        if (pload8(rq + 13u) == 1) lba = from_red_book(lba);
        return cdaudio_play(u->slot, lba, pload32(rq + 18u)) ? S_DONE : S_ERROR | S_DONE | 0x0Cu;
    }
    case 136:                                               /* resume */
        return cdaudio_resume(u->slot) ? S_DONE : S_ERROR | S_DONE | 0x0Cu;
    default:
        return S_ERROR | S_DONE | E_CMD;
    }
}

/* With the busy bit while the music plays */
static uint16_t answer(CPU *cpu, struct unit *u, uint32_t rq)
{
    const uint16_t status = request_to(cpu, u, rq);
    return status | (cdaudio_busy(u->slot) ? S_BUSY : 0);
}

/* The interrupt entry of the device */
bool cdrom_request(CPU *cpu)
{
    const uint32_t from = at(DRIVERS_SEG, DRIVERS_REQUEST);
    const uint32_t rq = at(pload16(from + 2u), pload16(from));
    const uint8_t unit = pload8(rq + 1u);
    pstore16(rq + 3u, unit < unit_count ? answer(cpu, &units[unit], rq) : S_ERROR | S_DONE | E_UNIT);
    return true;
}

/* ---- INT 2Fh AH=15h ------------------------------------------------------- */

static unsigned text_name(struct unit *u, unsigned which, uint32_t to)
{
    char name[38];
    const unsigned n = u->high_sierra ? 32 : 37;
    unsigned error = mount(u);
    if (error) return error;
    memset(name, 0, sizeof(name));
    if (u->high_sierra && which == 2) {
        /* none there */
    } else if (!read_bytes(u, VOLUME_SECTOR, u->high_sierra ? 726u + 32u * which : 702u + 37u * which, name, n)) {
        return ERR_NOT_READY;
    }
    for (unsigned i = n; i && (name[i - 1] == ' ' || !name[i - 1]); --i) name[i - 1] = 0;
    guest_write_block(to, name, sizeof(name));
    return 0;
}

/* The record of a file, as it is on the disc or (simple) in a common form */
static unsigned directory_entry(struct unit *u, const char *path, uint32_t to, bool simple)
{
    struct record r;
    uint32_t dir, pos;
    uint8_t b[256];
    const unsigned error = look_up(u, path, &r, &dir, &pos);
    if (error) return error;
    if (pos) {
        pos -= r.length;
        if (!read_bytes(u, dir, pos, b, r.length)) return ERR_NOT_READY;
    } else {
        if (!read_bytes(u, dir, 0, b, 34)) return ERR_NOT_READY;
        r.length = b[0];
    }
    if (!simple) {
        guest_write_block(to, b, r.length);
        return 0;
    }
    uint8_t c[65];
    memset(c, 0, sizeof(c));
    c[0] = b[1];                                            /* extended attributes */
    memcpy(c + 1, b + 2, 4);                                /* first sector */
    c[5] = (uint8_t)SECTOR;
    c[6] = (uint8_t)(SECTOR >> 8);
    memcpy(c + 7, b + 10, 4);                               /* size */
    memcpy(c + 11, b + 18, u->high_sierra ? 6 : 7);         /* time */
    c[18] = b[u->high_sierra ? 24 : 25];
    c[19] = b[26];                                          /* interleave */
    c[20] = b[27];
    memcpy(c + 21, b + 28, 2);
    c[23] = b[32];
    memcpy(c + 24, b + 33, b[32] < 38 ? b[32] : 38);
    c[62] = 1;                                              /* version */
    guest_write_block(to, c, sizeof(c));
    return 0;
}

static bool mscdex(CPU *cpu)
{
    const uint32_t to = at(CPU_ES, CPU_BX);
    if (!unit_letters) return false;
    switch (CPU_AL) {
    case 0x00:
        CPU_BX = unit_letters;
        CPU_CX = units[0].drive;
        return finish(cpu, 0);
    case 0x01:
        for (unsigned i = 0; i < unit_letters; ++i) {
            pstore8(to + 5u * i, (uint8_t)i);
            pstore32(to + 5u * i + 1u, (uint32_t)DRIVERS_SEG << 16 | DRIVERS_CD);
        }
        return finish(cpu, 0);
    case 0x0B:
        CPU_BX = 0xADAD;
        CPU_AX = unit_of(CPU_CX) ? 0x5AD8 : 0;
        return finish(cpu, 0);
    case 0x0C:
        CPU_BX = MSCDEX_VERSION;
        return finish(cpu, 0);
    case 0x0D:
        for (unsigned i = 0; i < unit_letters; ++i) pstore8(to + i, units[i].drive);
        return finish(cpu, 0);
    case 0x02: case 0x03: case 0x04: case 0x05: case 0x08: case 0x09: case 0x0E: case 0x0F: case 0x10:
        break;
    default:
        return finish(cpu, ERR_FUNCTION);
    }

    struct unit *u = unit_of(CPU_AL == 0x0F ? CPU_CL : CPU_CX);
    unsigned error;
    if (!u) return finish(cpu, ERR_DRIVE);
    switch (CPU_AL) {
    case 0x02: case 0x03: case 0x04:
        error = text_name(u, CPU_AL - 2u, to);
        break;
    case 0x05: {
        uint8_t type[16];
        const uint32_t lba = VOLUME_SECTOR + CPU_DX;
        error = lba < sectors(u) && read_guest(cpu, u, lba, 0, to, SECTOR, false) ? 0 : ERR_NOT_READY;
        if (error) break;
        guest_read_block(to, type, sizeof(type));
        const uint8_t kind = type[!memcmp(type + 1, "CD001", 5) ? 0 : 8];
        CPU_AX = kind == 1 || kind == 0xFF ? kind : 0;
        break;
    }
    case 0x08: {
        const uint32_t lba = (uint32_t)CPU_SI << 16 | CPU_DI, size = sectors(u);
        error = lba < size && CPU_DX <= size - lba && read_guest(cpu, u, lba, 0, to, CPU_DX * SECTOR, false) ?
                0 : ERR_NOT_READY;
        break;
    }
    case 0x0E:                                              /* only the main descriptor */
        if (CPU_BX > 1) error = ERR_FUNCTION;
        else if (CPU_BX) error = CPU_DH == 1 ? 0 : ERR_FUNCTION;
        else {
            CPU_DX = 0x0100;
            error = 0;
        }
        break;
    case 0x0F: {
        char path[128];
        read_path(path, to);
        error = directory_entry(u, path, at(CPU_SI, CPU_DI), CPU_CH & 1u);
        if (!error) CPU_AX = !u->high_sierra;
        break;
    }
    case 0x10:
        pstore8(to + 1u, (uint8_t)(u - units));
        pstore16(to + 3u, answer(cpu, u, to));
        error = 0;
        break;
    default:
        error = ERR_ACCESS;                                   /* write */
    }
    return finish(cpu, error);
}

bool cdrom_2fh(CPU *cpu)
{
    if (!unit_letters) return false;
    return CPU_AH == 0x11 ? redirector(cpu) : mscdex(cpu);
}

/* ---- start ---------------------------------------------------------------- */

unsigned cdrom_count(void)
{
    memset(units, 0, sizeof(units));
    unit_count = unit_letters = 0;
    for (int slot = 0; slot < 4; ++slot) {
        if (!pc_ata_is_cd_device(slot)) continue;
        unsigned changes = 0;
        pc_cd_sectors(slot, &changes, NULL);
        units[unit_count].slot = (uint8_t)slot;
        units[unit_count].drive = NO_DRIVE;
        units[unit_count++].reported = (uint8_t)changes;
    }
    return unit_count;
}

/* The first letters that nobody has, when all drivers are loaded */
void cdrom_assign(void)
{
    const uint32_t lol = at(FP_SEG(x86_FIXED_DATA), FP_OFF(x86_FIXED_DATA));
    const uint32_t far_cds = pload32(lol + offsetof(struct lol, CDSp));
    const uint8_t last = pload8(lol + offsetof(struct lol, lastdrive));
    uint8_t drive = pload8(lol + offsetof(struct lol, nblkdev));
    if (drive < 2) drive = 2;
    for (unit_letters = 0; unit_letters < unit_count && drive < last; ++drive) {
        const uint32_t cds = at((uint16_t)(far_cds >> 16), (uint16_t)far_cds) + drive * sizeof(struct cds);
        if (pload16(cds + offsetof(struct cds, cdsFlags))) continue;
        pstore16(cds + offsetof(struct cds, cdsFlags), CDSNETWDRV | CDSPHYSDRV);
        units[unit_letters++].drive = drive;
    }
    /* The letter of the first one, as MSCDEX leaves it in the header */
    if (unit_count) pstore8(at(DRIVERS_SEG, DRIVERS_CD) + 20u, unit_letters ? (uint8_t)(units[0].drive + 1u) : 0);
}
