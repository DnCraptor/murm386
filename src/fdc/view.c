/*
 * frank-dev — the file viewer (F3): text or hex, the whole file in memory.
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Up to 4 MB is read into the heap (PSRAM). Text is UTF-8 unless the file is
 * not valid UTF-8, then CP866; F8 cycles UTF-8, CP866, CP1251 for old files.
 */
#include "rt.h"
#include "screen.h"
#include "fs.h"
#include "ui.h"

#define VIEW_MAX (4u << 20)
struct view_state {
    char what[128];             /* to search for */
};
#define S ((struct view_state *)fdc_block[FDC_VIEW])
#define what (S->what)
FDC_STATE(struct view_state, FDC_VIEW);

#define A_TEXT 0x1B
#define A_BAR 0x30

typedef enum { ENC_UTF8, ENC_CP866, ENC_CP1251, ENC_COUNT } enc_t;
static const char *const enc_name[ENC_COUNT] = {"UTF-8", "CP866", "CP1251"};

typedef struct {
    uint8_t *d;
    uint32_t n;
    uint32_t *lines;     /* offsets of line starts */
    uint32_t nlines;
    enc_t enc;
} doc_t;

static bool index_lines(doc_t *doc) {
    uint32_t cap = 1024;
    doc->lines = malloc(cap * 4);
    doc->nlines = 0;
    if (!doc->lines) return false;
    doc->lines[doc->nlines++] = 0;
    for (uint32_t i = 0; i < doc->n; i++) {
        if ((i & 65535u) == 65535u) sys_poll();
        if (doc->d[i] != '\n' || i + 1 >= doc->n) continue;
        if (doc->nlines == cap) {
            uint32_t *nl = realloc(doc->lines, cap * 2 * 4);
            if (!nl) return false;
            doc->lines = nl, cap *= 2;
        }
        doc->lines[doc->nlines++] = i + 1;
        if ((doc->nlines & 4095) == 0) sys_poll();
    }
    return true;
}

static uint32_t next_cp(const doc_t *doc, uint32_t *p, uint32_t end) {
    const uint8_t b = doc->d[*p];
    switch (doc->enc) {
        case ENC_CP866: (*p)++; return cp866_to_uni(b);
        case ENC_CP1251: (*p)++; return cp1251_to_uni(b);
        default: return utf8_next_n(doc->d, end, p);
    }
}

static void draw_text(const doc_t *doc, uint32_t top, int left, int y0, int h) {
    const int W = vid_cols();
    for (int r = 0; r < h; r++) {
        scr_fill(0, y0 + r, W, 1, ' ', A_TEXT);
        const uint32_t ln = top + (uint32_t)r;
        if (ln >= doc->nlines) continue;
        uint32_t p = doc->lines[ln];
        const uint32_t end = ln + 1 < doc->nlines ? doc->lines[ln + 1] : doc->n;
        int col = 0;
        while (p < end && col - left < W) {
            const uint32_t c = next_cp(doc, &p, end);
            if (c == '\n' || c == '\r') continue;
            if (c == 0xFEFF) continue;                 /* a byte order mark */
            if (c == '\t') {
                col = (col + 8) & ~7;
                continue;
            }
            if (col >= left) scr_put(col - left, y0 + r, c < 0x20 ? 0x00B7 : c, A_TEXT);
            col++;
        }
    }
}

static void draw_hex(const doc_t *doc, uint32_t top, int y0, int h) {
    const int W = vid_cols();
    const int per = W >= 100 ? 24 : 16;
    for (int r = 0; r < h; r++) {
        scr_fill(0, y0 + r, W, 1, ' ', A_TEXT);
        const uint32_t off = (top + (uint32_t)r) * (uint32_t)per;
        if (off >= doc->n) continue;
        char s[16];
        snprintf(s, sizeof s, "%08lX:", (unsigned long)off);
        scr_puts(0, y0 + r, s, 0x13);
        for (int i = 0; i < per && off + (uint32_t)i < doc->n; i++) {
            const uint8_t c = doc->d[off + (uint32_t)i];
            snprintf(s, sizeof s, "%02X", c);
            scr_puts(10 + i * 3 + (i >= per / 2), y0 + r, s, A_TEXT);
            const uint32_t u = doc->enc == ENC_CP866 ? cp866_to_uni(c) : doc->enc == ENC_CP1251 ? cp1251_to_uni(c) : c;
            scr_put(10 + per * 3 + 2 + i, y0 + r, c < 0x20 || (doc->enc == ENC_UTF8 && c >= 0x80) ? 0x00B7 : u, 0x1F);
        }
    }
}

void cmdr_view(const char *path) {
    char native[128];
    int f = dos_encode(path, native, sizeof native) ? fdc_open(native) : -1;
    if (f < 0) {
        ui_msg(&UI_ERROR, "View", "Cannot open the file", "OK");
        return;
    }
    doc_t doc = {0};
    int32_t len = fdc_length(f);
    if (len < 0) {
        fdc_close(f);
        ui_msg(&UI_ERROR,"View","Cannot determine file size","OK");
        return;
    }
    const uint32_t fsz = (uint32_t)len;
    doc.n = fsz > VIEW_MAX ? VIEW_MAX : fsz;
    doc.d = malloc(doc.n + 1);
    uint32_t got = 0;
    while (doc.d && got < doc.n) {
        int nr = fdc_read(f, doc.d + got, doc.n - got > 16384 ? 16384 : doc.n - got);
        if (nr <= 0) break;
        got += nr;
        sys_poll();
    }
    fdc_close(f);
    if (!doc.d || got != doc.n) {
        ui_msg(&UI_ERROR, "View", doc.d ? "Read failed" : "Not enough memory", "OK");
        free(doc.d);
        return;
    }
    doc.enc = utf8_valid(doc.d, doc.n) ? ENC_UTF8 : ENC_CP866;
    if (!index_lines(&doc)) {
        ui_msg(&UI_ERROR, "View", "Not enough memory for line index", "OK");
        free(doc.lines);
        free(doc.d);
        return;
    }
    const int W = vid_cols(), H = vid_rows();
    const int y0 = 1, h = H - 2;
    bool hex = false;
    uint32_t top = 0, htop = 0;
    int left = 0;
    vid_cursor(0, 0, false);
    for (;;) {
        const int per = W >= 100 ? 24 : 16;
        const uint32_t hlines = (doc.n + (uint32_t)per - 1) / (uint32_t)per;
        char bar[FSX_PATH + 96];
        if (hex)
            snprintf(bar, sizeof bar, " %s   %lu bytes   offset %08lX", path, (unsigned long)fsz,
                     (unsigned long)(htop * (uint32_t)per));
        else
            snprintf(bar, sizeof bar, " %s   line %lu/%lu  col %d  %s%s", path, (unsigned long)(top + 1),
                     (unsigned long)doc.nlines, left + 1, enc_name[doc.enc], fsz > VIEW_MAX ? "  (first 4 MB)" : "");
        scr_putsn(0, 0, bar, W, A_BAR, true);
        if (hex) draw_hex(&doc, htop, y0, h);
        else draw_text(&doc, top, left, y0, h);
        const char *keys[10] = {"Help", NULL, NULL, hex ? "Text" : "Hex", NULL, NULL, "Search", enc_name[(doc.enc + 1) % ENC_COUNT],
                                NULL, "Quit"};
        ui_keybar(H - 1, keys);

        kbd_key_t k;
        sys_key(&k, -1);
        ui_keybar_key(H - 1, &k);
        uint32_t *t = hex ? &htop : &top;
        const uint32_t max = hex ? hlines : doc.nlines;
        const uint32_t last = max > (uint32_t)h ? max - (uint32_t)h : 0;
        switch (k.code) {
            case KEY_ESC: case KEY_F10: case KEY_F3: goto out;
            case KEY_F4:
                hex = !hex;
                if (hex) htop = doc.nlines ? doc.lines[top] / (uint32_t)per : 0;
                break;
            case KEY_F8: doc.enc = (enc_t)((doc.enc + 1) % ENC_COUNT); break;
            case KEY_F1:
                ui_msg(&UI_DIALOG, "Viewer",
                       "Arrows, PgUp, PgDn, Home, End: move\nF4: hex or text   F7: search\n"
                       "F8: the text's encoding (UTF-8, CP866, CP1251)\nEsc, F3, F10: back",
                       "OK");
                break;
            case KEY_UP: if (*t) (*t)--; break;
            case KEY_DOWN: if (*t < last) (*t)++; break;
            case KEY_PGUP: *t = *t > (uint32_t)h ? *t - (uint32_t)h : 0; break;
            case KEY_PGDN: *t = *t + (uint32_t)h < last ? *t + (uint32_t)h : last; break;
            case KEY_HOME: *t = 0, left = 0; break;
            case KEY_END: *t = last; break;
            case KEY_LEFT: if (left) left -= 8; break;
            case KEY_RIGHT: left += 8; break;
            case KEY_F7: {
                if (!ui_input("Search", "Text to find (exact bytes, UTF-8):", what, sizeof what) || !what[0]) break;
                const size_t wl = strlen(what);
                const uint32_t from = (hex ? htop * (uint32_t)per : (top < doc.nlines ? doc.lines[top] : 0)) + 1;
                uint32_t hit = UINT32_MAX;
                for (uint32_t i = from; i + wl <= doc.n; i++) {
                    if ((i & 65535u) == 0) sys_poll();
                    if (!memcmp(doc.d + i, what, wl)) { hit = i; break; }
                }
                if (hit == UINT32_MAX) { ui_msg(&UI_DIALOG, "Search", "Not found", "OK"); break; }
                if (hex) htop = hit / (uint32_t)per;
                else {
                    uint32_t lo = 0, hi = doc.nlines - 1;
                    while (lo < hi) {
                        const uint32_t mid = (lo + hi + 1) / 2;
                        if (doc.lines[mid] <= hit) lo = mid; else hi = mid - 1;
                    }
                    top = lo;
                }
                break;
            }
            default: break;
        }
    }
out:
    free(doc.lines);
    free(doc.d);
}
