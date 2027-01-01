/* SPDX-License-Identifier: GPL-3.0-or-later
 * FDC inside the firmware: memory, interrupts, files, programs. See rt.h. */
#include "rt.h"
#include <stdarg.h>
#include "../mem.h"
#include "../fdos/native_tool.h"

extern uint32_t get_uticks(void);

#define STACK_SIZE (40u * 1024u)
#define OWNER 0xfdc0u           /* of the memory: not a segment of a process */
#define NESTED 16u

typedef struct {
    const struct fdc_shell *shell;
    fdos_tool_stack outside;
    low_t low;
    uint16_t seg;
    uint32_t without;
    spawn_t result;
    bool go;
    uint16_t env, keep, kept;   /* segments; the size of what is in keep */
} rt_t;
void *fdc_block[FDC_BLOCKS];
#define RT ((rt_t *)fdc_block[FDC_RT])
static uint8_t depth;           /* how many FDC there are, one in the other */

/* ---- memory */
void *fdc_realloc(void *p, size_t size) {
    return fdos_tool_realloc((uint16_t)(OWNER + depth), p, size);
}

void *fdc_calloc(size_t count, size_t size) {
    void *p = fdc_realloc(NULL, count * size);
    if (p) memset(p, 0, count * size);
    return p;
}

uint32_t fdc_memory(void) { return fdos_tool_memory(); }
uint32_t fdc_memory_without(void) { return RT->without; }

/* ---- interrupts */
struct request { int number; regs_t *regs; };

static int outside(void *opaque) {
    const struct request *q = opaque;
    RT->shell->interrupt(RT->shell->context, q->number, q->regs);
    return 0;
}

void fdc_int(int number, regs_t *r) {
    struct request q = {number, r};
    void *mine[FDC_BLOCKS];
    const uint8_t level = depth;
    memcpy(mine, fdc_block, sizeof mine);
    fdos_tool_outside(&RT->outside, outside, &q);
    /* there may have been another FDC, and one that the machine's reset ended */
    memcpy(fdc_block, mine, sizeof mine);
    depth = level;
}

low_t *low_block(void) { return &RT->low; }
uint16_t low_seg(void) { return RT->seg; }

int dos_call(regs_t *r) {
    const uint32_t at = (uint32_t)RT->seg << 4;
    guest_write_block(at, &RT->low, sizeof RT->low);
    r->ds = r->es = RT->seg;
    fdc_int(0x21, r);
    guest_read_block(at, &RT->low, sizeof RT->low);
    return r->carry ? (r->ax ? r->ax : 1) : 0;
}

uint8_t phys_read8(uint32_t linear) { return pload8(linear); }
uint16_t phys_read16(uint32_t linear) { return pload16(linear); }
void phys_write16(uint32_t linear, uint16_t value) { pstore16(linear, value); }
void phys_write(uint32_t linear, const void *data, size_t size) { guest_write_block(linear, data, size); }

uint32_t dos_yield(void) {
    regs_t r = {0};
    fdc_int(0x28, &r);
    return get_uticks();
}

uint16_t dos_alloc_low(uint32_t bytes) {
    regs_t r = {.ax = 0x4800, .bx = (uint16_t)((bytes + 15u) >> 4)};
    fdc_int(0x21, &r);
    return r.carry ? 0 : r.ax;
}

void dos_free_low(uint16_t seg) {
    regs_t r = {.ax = 0x4900, .es = seg};
    fdc_int(0x21, &r);
}

/* ---- files */
static bool set_path(const char *name) {
    if (!name || strlen(name) >= sizeof RT->low.path) return false;
    strcpy(RT->low.path, name);
    return true;
}

int fdc_open(const char *name) {
    if (!set_path(name)) return -1;
    regs_t r = {.ax = 0x716c, .dx = 1, .si = LOW(path)};    /* a long name, too */
    int err = dos_call(&r);
    if (err == 0x7100) {
        r = (regs_t){.ax = 0x3d00, .dx = LOW(path)};
        err = dos_call(&r);
    }
    return err ? -1 : r.ax;
}

int fdc_create(const char *name) {
    if (!set_path(name)) return -1;
    regs_t r = {.ax = 0x3c00, .dx = LOW(path)};
    return dos_call(&r) ? -1 : r.ax;
}

/* Through a block of DOS that is there only now: programs have all the rest */
static int transfer(uint8_t ah, int handle, uint8_t *data, int size) {
    uint32_t part = 16384;
    uint16_t seg;
    int done = 0;
    if (size <= 0) return 0;
    if (part > (uint32_t)size) part = (uint32_t)size;
    while (!(seg = dos_alloc_low(part))) if ((part /= 2) < 512) return -1;
    while (done < size) {
        const uint32_t n = (uint32_t)(size - done) < part ? (uint32_t)(size - done) : part;
        if (ah == 0x40) guest_write_block((uint32_t)seg << 4, data + done, n);
        regs_t r = {.ax = (uint16_t)(ah << 8), .bx = (uint16_t)handle, .cx = (uint16_t)n, .ds = seg};
        fdc_int(0x21, &r);
        if (r.carry) { done = -1; break; }
        if (ah == 0x3f) guest_read_block((uint32_t)seg << 4, data + done, r.ax);
        done += r.ax;
        if (r.ax != n) break;
        dos_yield();
    }
    dos_free_low(seg);
    return done;
}

int fdc_read(int handle, void *data, int size) { return transfer(0x3f, handle, data, size); }
int fdc_write(int handle, const void *data, int size) { return transfer(0x40, handle, (uint8_t *)data, size); }

int fdc_close(int handle) {
    regs_t r = {.ax = 0x3e00, .bx = (uint16_t)handle};
    fdc_int(0x21, &r);
    return r.carry ? -1 : 0;
}

int32_t fdc_seek(int handle, int32_t offset, int origin) {
    regs_t r = {.ax = (uint16_t)(0x4200 | origin), .bx = (uint16_t)handle,
                .cx = (uint16_t)((uint32_t)offset >> 16), .dx = (uint16_t)offset};
    fdc_int(0x21, &r);
    return r.carry ? -1 : (int32_t)((uint32_t)r.dx << 16 | r.ax);
}

int32_t fdc_length(int handle) {
    const int32_t here = fdc_seek(handle, 0, SEEK_CUR), end = fdc_seek(handle, 0, SEEK_END);
    return here < 0 || end < 0 || fdc_seek(handle, here, SEEK_SET) < 0 ? -1 : end;
}

bool fdc_file(const char *name) {
    if (!set_path(name)) return false;
    regs_t r = {.ax = 0x7143, .dx = LOW(path)};
    int err = dos_call(&r);
    if (err == 0x7100) {
        r = (regs_t){.ax = 0x4300, .dx = LOW(path)};
        err = dos_call(&r);
    }
    return !err;
}

static void print(const char *s) {
    while (*s) {
        uint8_t *out = RT->low.tail;
        unsigned n = 0;
        while (*s && n < sizeof RT->low.tail - 1) {
            if (*s == '\n') out[n++] = '\r';
            out[n++] = (uint8_t)*s++;
        }
        regs_t r = {.ax = 0x4000, .bx = 1, .cx = (uint16_t)n, .dx = LOW(tail)};
        if (dos_call(&r) || r.ax != n) return;
    }
}

void fdc_printf(const char *format, ...) {
    char s[512];
    va_list args;
    va_start(args, format);
    vsnprintf(s, sizeof s, format, args);
    va_end(args);
    print(s);
}

void fdc_puts(const char *s) {
    print(s);
    print("\n");
}

/* ---- programs: as apps/api/dos_spawn.c does it */
int dos_getenv_copy(const char *name, char *out, size_t cap) {
    out[0] = 0;
    const uint16_t seg = pload16(((uint32_t)RT->shell->psp << 4) + 0x2cu);
    if (!seg) return 1;
    const uint32_t base = (uint32_t)seg << 4;
    const uint32_t size = (uint32_t)pload16(base - 16u + 3u) << 4;
    const size_t wanted = strlen(name);
    for (uint32_t pos = 0; pos < size && pload8(base + pos); ++pos) {
        const uint32_t start = base + pos;
        size_t i = 0;
        while (pos < size && pload8(base + pos)) ++pos;
        const uint32_t end = base + pos;
        while (i < wanted && start + i < end &&
               (pload8(start + i) & 0xdfu) == ((uint8_t)name[i] & 0xdfu)) ++i;
        if (i != wanted || pload8(start + i) != '=') continue;
        const uint32_t n = end - (start + (uint32_t)i + 1u);
        if (n >= cap) return -1;
        guest_read_block(start + (uint32_t)i + 1u, out, n);
        out[n] = 0;
        return 0;
    }
    return 1;
}

static bool candidate(const char *dir, size_t dn, const char *name, bool suffix,
                      char out[PROGRAM_PATH]) {
    static const char *const ext[] = {"", ".COM", ".EXE", ".ELF"};
    low_t *low = &RT->low;
    const bool slash = dn && dir[dn-1] != '\\' && dir[dn-1] != '/' && dir[dn-1] != ':';
    for (unsigned i = 0; i < (suffix ? 4u : 1u); ++i) {
        const int n = snprintf(low->path, sizeof low->path, "%.*s%s%s%s", (int)dn, dir,
                               slash ? "\\" : "", name, ext[i]);
        if (n >= (int)sizeof low->path) continue;
        memset(low->other, 0, sizeof low->other);
        regs_t r = {.ax = 0x6000, .si = LOW(path), .di = LOW(other)};   /* the full name */
        if (dos_call(&r) || !memchr(low->other, 0, sizeof low->other) || low->other[1] != ':') continue;
        r = (regs_t){.ax = 0x4300, .dx = LOW(other)};
        if (dos_call(&r) || (r.cx & 0x18u)) continue;       /* a directory, a label */
        strcpy(out, low->other);
        return true;
    }
    return false;
}

int dos_find_program(const char *name, char out[PROGRAM_PATH]) {
    out[0] = 0;
    const char *base = name;
    for (const char *p = name; *p; ++p)
        if (*p == '/' || *p == '\\' || *p == ':') base = p + 1;
    if (!*base || strlen(name) >= PROGRAM_PATH || strpbrk(name, "*?")) return -1;
    const bool suffix = !strchr(base, '.');
    if (candidate("", 0, name, suffix, out)) return 0;
    char paths[1024];
    if (base != name || dos_getenv_copy("PATH", paths, sizeof paths)) return 1;
    for (char *p = paths; p && *p;) {
        char *end = strchr(p, ';');
        size_t n = end ? (size_t)(end - p) : strlen(p);
        while (n && (*p == ' ' || *p == '\t')) ++p, --n;
        while (n && (p[n-1] == ' ' || p[n-1] == '\t')) --n;
        if (n >= 2 && p[0] == '"' && p[n-1] == '"') ++p, n -= 2;
        if (n && candidate(p, n, name, suffix, out)) return 0;
        p = end ? end + 1 : NULL;
    }
    return 1;
}

static void farptr(uint8_t *p, unsigned off) {
    const uint16_t v[2] = {(uint16_t)off, RT->seg};
    memcpy(p, v, sizeof v);
}

static bool make_tail(uint8_t tail[128], const char *const args[]) {
    size_t n = 0;
    for (; args && *args; ++args) {
        const char *p = *args;
        const size_t len = strlen(p);
        const bool quote = !len || strpbrk(p, " \t");
        if (strpbrk(p, "\"\r\n") || len > 126u || 1u + len + 2u*quote > 126u - n) return false;
        tail[1 + n++] = ' ';
        if (quote) tail[1 + n++] = '"';
        memcpy(tail + 1 + n, p, len);
        n += len;
        if (quote) tail[1 + n++] = '"';
    }
    tail[0] = (uint8_t)n;
    tail[1+n] = '\r';
    return true;
}

/* What INT 21h, AX=4B00h, gets */
static bool prepare(const char *path, const char *const args[], uint16_t env) {
    low_t *low = &RT->low;
    memset(low, 0, sizeof *low);
    if (!make_tail(low->tail, args) || !set_path(path)) return false;
    memcpy(low->params, &env, sizeof env);
    farptr(low->params + 2, LOW(tail));
    farptr(low->params + 6, LOW(fcb[0]));
    farptr(low->params + 10, LOW(fcb[1]));
    uint16_t si = LOW(tail) + 1;
    for (unsigned i = 0; i < 2; ++i) {
        regs_t r = {.ax = 0x2901, .si = si, .di = (uint16_t)(LOW(fcb) + i*sizeof low->fcb[0])};
        dos_call(&r);
        si = r.si;
    }
    return true;
}

int dos_spawn(const char *path, const char *const args[], uint16_t env, spawn_t *result) {
    memset(result, 0, sizeof *result);
    if (!prepare(path, args, env)) return -1;
    regs_t r = {.ax = 0x4b00, .dx = LOW(path), .bx = LOW(params)};
    if (dos_call(&r)) { result->error = r.ax; return -1; }
    r = (regs_t){.ax = 0x4d00};
    fdc_int(0x21, &r);
    result->type = hi(r.ax);
    result->code = lo(r.ax);
    return 0;
}

static bool leave(uint16_t env) {
    guest_write_block((uint32_t)RT->seg << 4, &RT->low, sizeof RT->low);
    RT->env = env;
    return RT->go = true;
}

bool fdc_leave(const char *path, const char *const args[], uint16_t env) {
    return prepare(path, args, env) && leave(env);
}

/* FCOM consumes the original /C command tail (quoting, pipes, redirection).
 * Never pass it through an argv re-quoting routine. */
bool fdc_leave_shell(const char *line) {
    low_t *low = &RT->low;
    if (strlen(line) > sizeof low->tail - 6) return false;
    memset(low, 0, sizeof *low);
    strcpy(low->path, "COMMAND.COM");
    low->tail[0] = (uint8_t)(snprintf((char *)low->tail + 1, sizeof low->tail - 1, " /C %s\r", line) - 1);
    farptr(low->params + 2, LOW(tail));
    farptr(low->params + 6, LOW(fcb[0]));
    farptr(low->params + 10, LOW(fcb[1]));
    return leave(0);
}

bool fdc_keep(const void *data, size_t size) {
    if (!(RT->keep = dos_alloc_low(size))) return false;
    guest_write_block((uint32_t)RT->keep << 4, data, size);
    RT->kept = (uint16_t)size;
    return true;
}

size_t fdc_kept(void *data, size_t size) {
    if (!RT->keep) return 0;
    if (size > RT->kept) size = RT->kept;
    guest_read_block((uint32_t)RT->keep << 4, data, size);
    dos_free_low(RT->keep);
    RT->keep = RT->kept = 0;
    return size;
}

const spawn_t *fdc_result(void) { return &RT->result; }

/* ---- the command */
static int body(void *opaque) {
    (void)opaque;
    return fdc_main();
}

bool fdc_possible(void) { return fdos_tool_memory() >= 256u * 1024u; }

/* What is left of FDC while a program runs: this, on the stack of the shell */
typedef struct {
    spawn_t result;
    bool go;
    uint16_t seg, env, keep, kept;
} between_t;

static bool visit(const struct fdc_shell *shell, between_t *b, int *rc) {
    const unsigned size[FDC_BLOCKS] = {
        [FDC_CMDR] = FDC_CMDR_size, [FDC_IDE] = FDC_IDE_size, [FDC_LANG] = FDC_LANG_size,
        [FDC_RT] = sizeof(rt_t), [FDC_RUN] = FDC_RUN_size, [FDC_SCREEN] = FDC_SCREEN_size,
        [FDC_VIEW] = FDC_VIEW_size,
    };
    void *before[FDC_BLOCKS];
    const uint32_t without = fdos_tool_memory();
    memcpy(before, fdc_block, sizeof before);
    ++depth;
    const uint16_t owner = (uint16_t)(OWNER + depth);
    fdos_tool_end(owner);               /* of one that a reset ended */
    bool ok = fdc_possible();
    for (unsigned i = 0; i < FDC_BLOCKS; ++i)
        ok = (fdc_block[i] = ok ? fdc_calloc(1, size[i]) : NULL) != NULL;
    void *const stack = ok ? fdc_realloc(NULL, STACK_SIZE) : NULL;
    b->go = false;
    if (stack) {
        RT->shell = shell;
        RT->without = without;
        RT->seg = b->seg;
        RT->keep = b->keep;
        RT->kept = b->kept;
        RT->result = b->result;
        *rc = fdos_tool_run(stack, STACK_SIZE, &RT->outside, body, NULL);
        *b = (between_t){RT->result, RT->go, b->seg, RT->env, RT->keep, RT->kept};
    } else
        shell->print(shell->context, "Not enough XMS memory.\n");
    fdos_tool_end(owner);
    --depth;
    memcpy(fdc_block, before, sizeof before);
    return b->go;
}

static void free_low(const struct fdc_shell *shell, uint16_t seg) {
    regs_t r = {.ax = 0x4900, .es = seg};
    if (seg) shell->interrupt(shell->context, 0x21, &r);
}

static void between(const struct fdc_shell *shell, between_t *b) {
    regs_t r = {.ax = 0x4b00, .dx = LOW(path), .bx = LOW(params), .ds = b->seg, .es = b->seg};
    shell->interrupt(shell->context, 0x21, &r);
    b->result = (spawn_t){.error = r.carry ? (r.ax ? r.ax : 1) : 0};
    if (!r.carry) {
        r = (regs_t){.ax = 0x4d00};
        shell->interrupt(shell->context, 0x21, &r);
        b->result.type = hi(r.ax);
        b->result.code = lo(r.ax);
    }
    free_low(shell, b->env);
}

int fdc_command(const struct fdc_shell *shell) {
    between_t b = {0};
    int rc = 1;
    if (!fdc_possible() || depth == NESTED - 1) {
        shell->print(shell->context, "Not enough XMS memory.\n");
        return 1;
    }
    regs_t r = {.ax = 0x4800, .bx = (sizeof(low_t) + 15u) >> 4};
    shell->interrupt(shell->context, 0x21, &r);
    if (r.carry) {
        shell->print(shell->context, "Not enough memory.\n");
        return 1;
    }
    b.seg = r.ax;
    while (visit(shell, &b, &rc)) between(shell, &b);
    free_low(shell, b.keep);            /* there was no memory to come back */
    free_low(shell, b.seg);
    return rc;
}
