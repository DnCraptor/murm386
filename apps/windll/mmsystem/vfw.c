/*
 * vfw.c - the codecs of vfw.h: found, opened, given the frames.
 *
 * A codec is an installable driver whose DriverProc has the ICM_ messages
 * too. Its structures, the frames and the pictures are in its own memory
 * (driver_alloc), where far pointers reach them; WINN reads and writes them
 * there.
 *
 * Copyright (c) 2026 murm386 contributors. MIT License.
 */
#include <stddef.h>
#include <string.h>
#include "windows.h"
#include "windll.h"
#include "vfw.h"

#define NE (__win_dll_ne)

#define FOURCC(a, b, c, d) ((uint32_t)(a) | (uint32_t)(b) << 8 | (uint32_t)(c) << 16 | (uint32_t)(d) << 24)
#define VIDC FOURCC('v', 'i', 'd', 'c')

#define ICM_DECOMPRESS_GET_FORMAT   0x400au
#define ICM_DECOMPRESS_QUERY        0x400bu
#define ICM_DECOMPRESS_BEGIN        0x400cu
#define ICM_DECOMPRESS              0x400du
#define ICM_DECOMPRESS_END          0x400eu
#define ICM_DECOMPRESS_GET_PALETTE  0x401eu
#define ICMODE_DECOMPRESS           2u
#define ICDECOMPRESS_HURRYUP        0x80000000ul
#define ICDECOMPRESS_NOTKEYFRAME    0x08000000ul

#define HEADER 40u                      /* a BITMAPINFOHEADER */
#define PARAMS 24u                      /* ICOPEN, ICDECOMPRESS */
#define SPARE 64u                       /* what a codec may read past a chunk's end */

static uint16_t get16(const uint8_t *p) { return (uint16_t)(p[0] | (uint16_t)p[1] << 8); }
static uint32_t get32(const uint8_t *p) { return get16(p) | (uint32_t)get16(p + 2) << 16; }
static void put16(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static void put32(uint8_t *p, uint32_t v) { put16(p, v); put16(p + 2, v >> 16); }

/* the files the codecs of Windows 3.x are known by, where SYSTEM.INI (it
 * may be WINN's own) does not tell */
static const struct { char fourcc[5], file[11]; } known[] = {
    { "IV31", "IR32.DLL" }, { "IV31", "IR30.DLL" }, { "IV31", "INDEOV.DRV" },
    { "IV32", "IR32.DLL" }, { "IV32", "IR30.DLL" },
    { "YVU9", "IR21_R.DLL" }, { "YVU9", "INDEOV.DRV" },
    { "RT21", "IR21_R.DLL" }, { "RT21", "INDEOV.DRV" },
    { "CVID", "ICCVID.DRV" }, { "MSVC", "MSVIDC.DRV" }, { "CRAM", "MSVIDC.DRV" },
    { "MRLE", "MSRLE.DRV" },
};

/* a message to the codec: its answer (an ICERR_: below 0), or -1 if it is
 * no more */
static int32_t tell(winn_vfw *v, uint16_t msg, uint32_t l1, uint32_t l2)
{
    uint32_t r;
    return v->driver && NE->driver_send(v->driver, msg, l1, l2, &r) ? (int32_t)r : -1;
}

/* the picture as a DIB of so many bits: 1 if the codec gives it */
static int offered(winn_vfw *v, int bits)
{
    uint8_t *f = v->out_format;
    const uint32_t width = get32(v->in_format + 4);
    int32_t height = (int32_t)get32(v->in_format + 8);
    if (height < 0)
        height = -height;
    memset(f, 0, HEADER + 1024u);
    /* what it proposes, if it does; then what is wanted */
    if (tell(v, ICM_DECOMPRESS_GET_FORMAT, v->in_format_at, v->out_format_at) < 0 ||
        get32(f) != HEADER || get16(f + 14) != bits)
        memset(f, 0, HEADER + 1024u);
    put32(f, HEADER);
    put32(f + 4, width);
    put32(f + 8, (uint32_t)height);
    put16(f + 12, 1);
    put16(f + 14, (uint32_t)bits);
    put32(f + 16, BI_RGB);
    v->out_size = (width * (uint32_t)bits + 31u) / 32u * 4u * (uint32_t)height;
    put32(f + 20, v->out_size);
    if (bits == 8) {                    /* its colours, or else the movie's */
        put32(f + 32, 256);
        if (tell(v, ICM_DECOMPRESS_GET_PALETTE, v->in_format_at, v->out_format_at) < 0 &&
            get16(v->in_format + 14) == 8)
            memcpy(f + HEADER, v->in_format + get32(v->in_format), 1024u);
    }
    return tell(v, ICM_DECOMPRESS_QUERY, v->in_format_at, v->out_format_at) == 0;
}

static uint32_t block(winn_vfw *v, uint32_t n, uint8_t **at)
{
    void *p = NULL;
    const uint32_t far = NE->driver_alloc(v->driver, n, &p);
    *at = (uint8_t *)p;
    return far;
}

/* the codec opened (by its key in SYSTEM.INI, or its file): 1 if it takes
 * the movie */
static int opened(winn_vfw *v, const char *name, const char *section, uint32_t handler,
                  const uint8_t *format, uint32_t format_size, uint32_t largest)
{
    static const uint8_t deep[4] = { 16, 24, 32, 8 }, shallow[4] = { 8, 16, 24, 32 };
    uint8_t open[PARAMS], *out;
    uint32_t at;
    put32(open, PARAMS);
    put32(open + 4, VIDC);
    put32(open + 8, handler);
    put32(open + 12, 0x0104);           /* VfW's version, 1.1's */
    put32(open + 16, ICMODE_DECOMPRESS);
    put32(open + 20, 0);
    memset(v, 0, sizeof(*v));
    v->driver = NE->driver_open(name, section, open, PARAMS);
    if (!v->driver)
        return 0;
    /* (with room for 256 colours after its header, whatever it has) */
    v->in_format_at = block(v, format_size + 1024u, &v->in_format);
    v->out_format_at = block(v, HEADER + 1024u, &v->out_format);
    v->params_at = block(v, PARAMS, &v->params);
    if (!v->in_format_at || !v->out_format_at || !v->params_at)
        goto no;
    memcpy(v->in_format, format, format_size);
    const uint8_t *bits = get16(format + 14) <= 8 ? shallow : deep;
    int i = 0;
    while (i < 4 && !offered(v, bits[i]))
        i++;
    if (i == 4)
        goto no;
    v->bits = bits[i];
    v->colors = v->out_format + HEADER;
    const uint32_t in_at = block(v, largest + SPARE, &v->in);
    at = block(v, v->out_size, &out);
    v->out = out;
    if (!in_at || !at ||
        tell(v, ICM_DECOMPRESS_BEGIN, v->in_format_at, v->out_format_at) != 0)
        goto no;
    put32(v->params + 4, v->in_format_at);
    put32(v->params + 8, in_at);
    put32(v->params + 12, v->out_format_at);
    put32(v->params + 16, at);
    put32(v->params + 20, 0);
    return 1;
no:
    winn_vfw_close(v);
    return 0;
}

static const char *base_of(const char *path)
{
    const char *base = path;
    for (; *path; path++)
        if (*path == '\\' || *path == '/' || *path == ':')
            base = path + 1;
    return base;
}

/* the codec of a FOURCC: SYSTEM.INI's, or a file it is known by */
static int find(winn_vfw *v, uint32_t handler, const uint8_t *format, uint32_t format_size,
                uint32_t largest)
{
    static const char *const sections[] = { "drivers", "Installable Compressors" /* 1.0's */ };
    char key[10] = "VIDC.", file[128] = "", *end = file;
    int n = 0;
    for (; n < 4; n++) {
        const char c = (char)(handler >> (8 * n));
        if (c <= ' ' || c > '~' || c == '=')
            break;
        key[5 + n] = c;
    }
    key[5 + n] = 0;
    if (n < 3)                          /* none, or a number (BI_RGB ...) */
        return 0;
    for (int s = 0; s < 2 && !file[0]; s++) {
        GetPrivateProfileString(sections[s], key, "", file, sizeof(file), "SYSTEM.INI");
        if (file[0] && opened(v, key, sections[s], handler, format, format_size, largest))
            return 1;
    }
    while (*end && *end != ' ' && *end != '\t')
        end++;
    *end = 0;
    for (unsigned i = 0; i < sizeof(known) / sizeof(known[0]); i++)
        if (!lstrcmpi(key + 5, known[i].fourcc) && lstrcmpi(base_of(file), known[i].file) &&
            opened(v, known[i].file, NULL, handler, format, format_size, largest))
            return 1;
    return 0;
}

int winn_vfw_open(winn_vfw *v, uint32_t handler, const uint8_t *format, uint32_t format_size,
                  uint32_t largest)
{
    memset(v, 0, sizeof(*v));
    if (!NE || NE->size < WIN_DLL_NE_DRIVER_SIZE || format_size < HEADER ||
        get32(format) < HEADER || get32(format) > format_size)
        return 0;
    const uint32_t compression = get32(format + 16);
    return find(v, handler, format, format_size, largest) ||
           (compression != handler && find(v, compression, format, format_size, largest));
}

int winn_vfw_frame(winn_vfw *v, uint32_t size, int key, int shown)
{
    uint32_t r;
    if (!v->driver)
        return 0;
    put32(v->in_format + 20, size);     /* biSizeImage */
    put32(v->params, (key ? 0 : ICDECOMPRESS_NOTKEYFRAME) | (shown ? 0 : ICDECOMPRESS_HURRYUP));
    return NE->driver_send(v->driver, ICM_DECOMPRESS, v->params_at, PARAMS, &r);
}

void winn_vfw_close(winn_vfw *v)
{
    if (v->driver) {
        if (v->params && get32(v->params + 4))      /* it began */
            tell(v, ICM_DECOMPRESS_END, 0, 0);
        NE->driver_close(v->driver);
    }
    memset(v, 0, sizeof(*v));
}
