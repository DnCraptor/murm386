/*
 * The audio tracks of CD-ROM images.
 *
 * What an image itself does not say is in a text beside it, with the same name:
 *
 *   NAME.cue     by most programs; the tracks are in one file or in many
 *   NAME.toc     by cdrdao
 *   none         NAME01.iso with NAME02.cdr, NAME03.cdr...: what bchunk leaves
 *
 * Core 0 reads the card into a ring in PSRAM, 2 KB at a time, and the mixer on
 * core 1 takes a frame of it for each of its own: both have 44100 a second.
 * The ring has 0.37 s. That bridges what else the card has to do.
 */
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "pico.h"
#include "hardware/sync.h"
#include "ff.h"
#include "sdcard.h"
#include "cdaudio.h"

#define SLOTS           4
#define MAX_TRACKS      99
#define FRAMES          75u
#define SECTOR_RAW      2352u
#define SAMPLES         588u            /* stereo samples of a sector */
#define RING            16384u          /* stereo samples */
#define AT_ONCE         2048u           /* bytes */
#define PATH            300

struct track {
    uint32_t start;                     /* INDEX 01 on the disc */
    uint32_t begin, end;                /* what the file has of it */
    uint32_t offset;                    /* of `begin` in the file */
    uint16_t size;                      /* of a sector there */
    uint16_t name;
    uint8_t control;
    uint8_t swap;                       /* the high byte is the first one */
};

struct disc {
    struct track t[MAX_TRACKS];
    uint32_t leadout;
    uint16_t used;                      /* of text */
    uint8_t count, first;
    char text[8192];                    /* the folder, and the names of the files */
};

struct memory {
    uint32_t ring[RING];
    struct disc disc[SLOTS];
    FIL file, list;
    char path[PATH], line[PATH];
};
_Static_assert(sizeof(struct memory) <= CDAUDIO_MEMORY_SIZE, "cdaudio memory");

static struct memory *m;
volatile bool cdaudio_active;           /* there is something to be read or heard */

/* The mixer owns tail, core 0 the rest. mixing: it is at it. */
static volatile uint32_t head, tail;
static volatile bool running, mixing;
static uint16_t gain[2] = { 256, 256 };
static uint8_t from_channel[2] = { 0, 1 };

static uint8_t channel_volume[2] = { 255, 255 }, sb_volume[2] = { 31, 31 };
static int8_t slot_now = -1;
static bool paused, filling;
static uint32_t first_lba, end_lba;     /* of what is played */
static uint32_t base;                   /* tail at first_lba */
static uint32_t next_lba, next_byte;    /* to be read */
static int16_t file_track = -1;         /* whose file is open */

void cdaudio_set_memory(void *memory)
{
    m = memory;
    if (m) memset(m, 0, sizeof(*m));
}

bool cdaudio_present(void) { return m != NULL; }

/* ---- the list of tracks --------------------------------------------------- */

static char *word(char **p)
{
    char *s = *p;
    while (*s == ' ' || *s == '\t') ++s;
    if (!*s || *s == '\r' || *s == '\n' || (s[0] == '/' && s[1] == '/')) return NULL;
    const char end = *s == '"' ? '"' : ' ';
    if (end == '"') ++s;
    char *e = s;
    while (*e && *e != '\r' && *e != '\n' && *e != end && !(end == ' ' && *e == '\t')) ++e;
    *p = *e ? e + 1 : e;
    *e = 0;
    return s;
}

/* MM:SS:FF, or a number of samples */
static bool time_of(const char *s, uint32_t *t)
{
    if (!s || *s < '0' || *s > '9') return false;
    char *e;
    const uint32_t a = strtoul(s, &e, 10);
    if (*e != ':') {
        *t = a / SAMPLES;
        return !*e;
    }
    const uint32_t b = strtoul(e + 1, &e, 10);
    if (*e != ':') return false;
    *t = (a * 60u + b) * FRAMES + strtoul(e + 1, &e, 10);
    return true;
}

static bool add_text(struct disc *d, const char *s, uint16_t *at)
{
    const size_t n = strlen(s) + 1u;
    if (n > sizeof(d->text) - d->used) return false;
    memcpy(d->text + d->used, s, n);
    *at = d->used;
    d->used = (uint16_t)(d->used + n);
    return true;
}

/* Into m->path; the folder is the first text */
static bool full_path(const struct disc *d, unsigned name)
{
    const size_t n = strlen(d->text);
    if (n + strlen(d->text + name) >= sizeof(m->path)) return false;
    strcpy(m->path, d->text);
    strcpy(m->path + n, d->text + name);
    return true;
}

static bool open_list(const struct disc *d, unsigned name)
{
    return full_path(d, name) && f_open(&m->list, m->path, FA_READ) == FR_OK;
}

/* A file that the list names, without its folder. If it is not there, the image
 * itself takes the place of the first one: it has got another name. */
static bool add_file(struct disc *d, const char *s, unsigned image, bool first, uint16_t *at, uint32_t *size)
{
    for (const char *p = s; *p; ++p)
        if (*p == '/' || *p == '\\') s = p + 1;
    if (!add_text(d, s, at)) return false;
    if (!full_path(d, *at)) return false;
    FIL *f = &m->file;
    if (f_open(f, m->path, FA_READ) != FR_OK) {
        if (!first) return false;
        *at = (uint16_t)image;
        if (!full_path(d, image) || f_open(f, m->path, FA_READ) != FR_OK) return false;
    }
    *size = (uint32_t)f_size(f);
    f_close(f);
    return true;
}

static uint16_t mode_size(const char *mode)
{
    const char *s = strchr(mode, '/');
    return (uint16_t)(s ? atoi(s + 1) : 0);
}

static bool read_cue(struct disc *d, unsigned image)
{
    uint16_t name = 0;
    uint32_t size = 0, file_lba = 0, gaps = 0, gap = 0;
    uint32_t last_time = 0, last_offset = 0;    /* in the file: from there on ... */
    uint16_t last_sector = 0;                   /* ... its sectors are so large */
    bool any = false, binary = false, swap = false, open = false, new_file = false;
    struct track *t = NULL;

    while (f_gets(m->line, sizeof(m->line), &m->list)) {
        char *p = m->line, *w = word(&p);
        if (w && !strncmp(w, "\xEF\xBB\xBF", 3)) w += 3;
        if (!w) continue;
        if (!strcasecmp(w, "FILE")) {
            if (t && open) return false;                    /* a track without INDEX 01 */
            if (any && last_sector) {                       /* the end of the last file */
                const uint32_t n = last_time + (size - last_offset) / last_sector;
                t->end = file_lba + gaps + n;
                file_lba += n;
            }
            w = word(&p);
            if (!w || !add_file(d, w, image, !any, &name, &size)) return false;
            w = word(&p);
            swap = w && !strcasecmp(w, "MOTOROLA");
            binary = swap || (w && !strcasecmp(w, "BINARY"));
            any = new_file = true;
            last_time = last_offset = last_sector = 0;
        } else if (!strcasecmp(w, "TRACK")) {
            w = word(&p);
            if (!any || !binary || !w || open || d->count == MAX_TRACKS) return false;
            if (!d->count) d->first = (uint8_t)atoi(w);
            w = word(&p);
            if (!w) return false;
            t = &d->t[d->count++];
            const bool audio = !strcasecmp(w, "AUDIO");
            t->size = audio ? SECTOR_RAW : mode_size(w);
            if (t->size < 2048u || t->size > 2448u) return false;
            t->control = audio ? 0x01 : 0x41;
            t->swap = swap;
            t->name = name;
            t->begin = UINT32_MAX;
            gap = 0;
            open = true;
        } else if (!strcasecmp(w, "PREGAP")) {
            uint32_t n;
            if (!t || !time_of(word(&p), &n)) return false;
            gaps += n;
            gap = n;
        } else if (!strcasecmp(w, "INDEX")) {
            uint32_t at;
            w = word(&p);
            if (!t || !w || !time_of(word(&p), &at)) return false;
            const int index = atoi(w);
            if (index > 1) continue;
            if (at < last_time) return false;
            if (t->begin == UINT32_MAX) {
                last_offset += (at - last_time) * last_sector;
                last_time = at;
                last_sector = t->size;
                if (last_offset > size) return false;
                t->begin = file_lba + gaps + at;
                t->offset = last_offset;
                if (t != d->t && !new_file) t[-1].end = t->begin - gap;
                new_file = false;
            }
            if (index == 1) {
                t->start = file_lba + gaps + at;
                open = false;
            }
        }
    }
    if (!t || open || !last_sector) return false;
    t->end = file_lba + gaps + last_time + (size - last_offset) / last_sector;
    return true;
}

/* A track is silence, if at all, and then one piece of a file */
static bool read_toc(struct disc *d, unsigned image)
{
    struct track *t = NULL;
    uint32_t lba = 0, silence = 0;
    bool any = false, file = false;

    while (f_gets(m->line, sizeof(m->line), &m->list)) {
        char *p = m->line, *w = word(&p);
        uint32_t n = 0;
        if (!w) continue;
        if (!strcmp(w, "TRACK")) {
            if ((t && !file) || d->count == MAX_TRACKS || !(w = word(&p))) return false;
            t = &d->t[d->count++];
            d->first = 1;
            const bool audio = !strcmp(w, "AUDIO");
            t->size = audio || strstr(w, "RAW") ? SECTOR_RAW : !strcmp(w, "MODE2") ? 2336 : 2048;
            t->control = audio ? 0x01 : 0x41;
            t->start = lba;
            silence = 0;
            file = false;
        } else if (!t) {
            continue;
        } else if (!strcmp(w, "SILENCE") || !strcmp(w, "ZERO") || !strcmp(w, "PREGAP")) {
            const bool pregap = *w == 'P';
            do w = word(&p); while (w && (*w < '0' || *w > '9'));   /* ZERO has a mode */
            if (file || !time_of(w, &n)) return false;
            silence += n;
            lba += n;
            if (pregap) t->start = lba;
        } else if (!strcmp(w, "START")) {
            w = word(&p);
            if (w && !time_of(w, &n)) return false;
            t->start = w ? (file ? t->begin - silence : lba - silence) + n : lba;
        } else if (!strcmp(w, "FILE") || !strcmp(w, "AUDIOFILE") || !strcmp(w, "DATAFILE")) {
            const bool data = *w == 'D';
            uint32_t size, from = 0, length = UINT32_MAX;
            if (file || !(w = word(&p)) || !add_file(d, w, image, !any, &t->name, &size)) return false;
            any = file = true;
            w = word(&p);
            if (w && *w == '#') {
                t->offset = strtoul(w + 1, NULL, 10);
                w = word(&p);
            }
            if (!data && w) {
                if (!time_of(w, &from)) return false;
                w = word(&p);
            }
            if (w && !time_of(w, &length)) return false;
            t->offset += from * t->size;
            if (t->offset > size) return false;
            n = (size - t->offset) / t->size;
            if (n > length) n = length;
            t->begin = lba;
            lba += n;
            t->end = lba;
        }
    }
    for (unsigned i = 0; i < d->count; ++i)
        if (d->t[i].offset & 3u) return false;
    return t && file;
}

/* NAME01.iso, NAME02.cdr, NAME03.cdr... */
static bool find_cdr(struct disc *d, char *name)
{
    char *dot = strrchr(name, '.');
    uint32_t size, lba = 0;
    if (!dot || dot - name < 2 || dot[-2] != '0' || dot[-1] != '1') return false;
    for (unsigned i = 1; i <= MAX_TRACKS; ++i) {
        struct track *t = &d->t[d->count];
        dot[-2] = (char)('0' + i / 10u);
        dot[-1] = (char)('0' + i % 10u);
        if (i == 2) strcpy(dot, ".cdr");
        const uint16_t used = d->used;
        if (!add_text(d, name, &t->name) || !open_list(d, t->name)) {
            d->used = used;
            break;
        }
        size = (uint32_t)f_size(&m->list);
        f_close(&m->list);
        if (i == 2) lba += 150;
        t->size = i > 1 ? SECTOR_RAW : 2048u;
        t->control = i > 1 ? 0x01 : 0x41;
        t->start = t->begin = lba;
        lba += size / t->size;
        t->end = lba;
        ++d->count;
    }
    d->first = 1;
    return d->count > 1;
}

static void read_list(struct disc *d, const char *image)
{
    uint16_t folder, name, other;
    char n[PATH];
    const char *slash = strrchr(image, '/');
    if (!slash) slash = strrchr(image, '\\');
    if (!slash) slash = strchr(image, ':');
    slash = slash ? slash + 1 : image;
    if (strlen(image) >= PATH - 4u) return;
    memcpy(n, image, (size_t)(slash - image));
    n[slash - image] = 0;
    add_text(d, n, &folder);
    strcpy(n, slash);
    add_text(d, n, &name);
    char *dot = strrchr(n, '.');
    if (!dot) return;
    const uint16_t used = d->used;
    for (unsigned kind = 0; kind < 3; ++kind) {
        bool ok;
        d->used = used;
        d->count = 0;
        memset(d->t, 0, sizeof(d->t));
        if (kind == 2) {
            strcpy(n, slash);
            ok = find_cdr(d, n);
        } else {
            strcpy(dot, kind ? ".toc" : ".cue");
            if (!add_text(d, n, &other) || !open_list(d, other)) continue;
            ok = kind ? read_toc(d, name) : read_cue(d, name);
            f_close(&m->list);
        }
        if (ok) {
            d->leadout = d->t[d->count - 1].end;
            return;
        }
    }
    d->count = 0;
}

void cdaudio_insert(int slot, const char *image)
{
    if (!m || slot < 0 || slot >= SLOTS) return;
    struct disc *d = &m->disc[slot];
    if (slot == slot_now) {
        cdaudio_stop();
        cdaudio_stop();
    }
    memset(d, 0, sizeof(*d));
    if (image) read_list(d, image);
}

unsigned cdaudio_tracks(int slot, unsigned *first)
{
    if (!m) return 0;
    if (first) *first = m->disc[slot].first;
    return m->disc[slot].count;
}

uint32_t cdaudio_leadout(int slot) { return m ? m->disc[slot].leadout : 0; }

bool cdaudio_track(int slot, unsigned number, uint32_t *lba, uint8_t *control)
{
    if (!m) return false;
    const struct disc *d = &m->disc[slot];
    if (number < d->first || number - d->first >= d->count) return false;
    *lba = d->t[number - d->first].start;
    *control = d->t[number - d->first].control;
    return true;
}

/* The last track whose start is not behind it */
bool cdaudio_find(int slot, uint32_t lba, struct cdaudio_place *place)
{
    if (!m) return false;
    const struct disc *d = &m->disc[slot];
    if (!d->count) return false;
    unsigned i = d->count - 1u;
    while (i && lba < d->t[i - 1u].end) --i;
    place->lba = lba;
    place->start = d->t[i].start;
    place->track = (uint8_t)(d->first + i);
    place->index = lba >= d->t[i].start;
    place->control = d->t[i].control;
    return true;
}

/* ---- the player ----------------------------------------------------------- */

static uint32_t position(void) { return first_lba + (tail - base) / SAMPLES; }
static bool finished(void) { return next_lba >= end_lba && head == tail; }

/* The mixer does not look at the ring after this */
static void halt(void)
{
    running = false;
    __dmb();
    while (mixing) tight_loop_contents();
}

static void start(uint32_t lba)
{
    halt();
    head = base = tail;
    first_lba = next_lba = lba;
    next_byte = 0;
    paused = false;
    filling = true;
    __dmb();
    running = cdaudio_active = true;
}

bool cdaudio_play(int slot, uint32_t lba, uint32_t count)
{
    struct cdaudio_place p;
    if (!m || !cdaudio_find(slot, lba, &p) || lba >= m->disc[slot].leadout) return false;
    /* (the gap before the first audio track counts as audio) */
    if (p.control != 0x01) return false;
    halt();
    if (slot != slot_now) file_track = -1;
    slot_now = (int8_t)slot;
    end_lba = m->disc[slot].leadout;
    if (count < end_lba - lba) end_lba = lba + count;
    start(lba);
    return true;
}

void cdaudio_stop(void)
{
    if (slot_now < 0) return;
    halt();
    if (!paused && !finished()) {
        first_lba = position();
        base = tail;
        paused = true;
    } else {
        paused = false;
        first_lba = end_lba = next_lba = 0;
    }
    head = base = tail;
    cdaudio_active = false;
    file_track = -1;                    /* the card may be another one by then */
}

bool cdaudio_resume(int slot)
{
    if (slot != slot_now || !paused) return false;
    start(first_lba);
    return true;
}

bool cdaudio_busy(int slot) { return slot == slot_now && cdaudio_active && !finished(); }

bool cdaudio_status(int slot, uint32_t *from, uint32_t *to)
{
    *from = slot == slot_now ? position() : 0;
    *to = slot == slot_now ? end_lba : 0;
    return slot == slot_now && paused;
}

static void set_gain(void)
{
    /* 2 dB for each step of the Sound Blaster's */
    for (unsigned i = 0; i < 2; ++i) {
        uint32_t g = 65536u;
        for (unsigned v = sb_volume[i]; v < 31u; ++v) g = g * 203u / 256u;
        gain[i] = (uint16_t)(g * (channel_volume[i] + (channel_volume[i] >> 7)) >> 16);
    }
}

void cdaudio_channels(const uint8_t input[2], const uint8_t volume[2])
{
    for (unsigned i = 0; i < 2; ++i) {
        from_channel[i] = input[i] & 1u;
        channel_volume[i] = input[i] < 2 ? volume[i] : 0;
    }
    set_gain();
}

void cdaudio_sb_volume(unsigned left, unsigned right)
{
    sb_volume[0] = (uint8_t)(left & 31u);
    sb_volume[1] = (uint8_t)(right & 31u);
    set_gain();
}

/* The next bytes of the disc into the ring: the number of them */
static uint32_t read_some(uint8_t *to, uint32_t n)
{
    const struct disc *d = &m->disc[slot_now];
    unsigned i = 0;
    while (i < d->count && next_lba >= d->t[i].end) ++i;
    const struct track *t = &d->t[i];
    const uint32_t stop = i == d->count ? end_lba : next_lba < t->begin ? t->begin : t->end;
    const uint32_t left = ((stop < end_lba ? stop : end_lba) - next_lba) * SECTOR_RAW - next_byte;
    if (n > left) n = left;
    bool ok = false;
    if (i < d->count && next_lba >= t->begin && t->control == 0x01) {
        const FSIZE_t at = t->offset + (FSIZE_t)(next_lba - t->begin) * SECTOR_RAW + next_byte;
        ok = file_track >= 0 && d->t[file_track].name == t->name;
        if (!ok) {
            file_track = -1;
            ok = full_path(d, t->name) && f_open(&m->file, m->path, FA_READ) == FR_OK;
            if (ok) file_track = (int16_t)i;
        }
        /* Whole sectors of the card go into the ring without a copy */
        const uint32_t aside = (uint32_t)(at + n) % 512u;
        if (n > aside) n -= aside;
        UINT got = 0;
        ok = ok && (f_tell(&m->file) == at || f_lseek(&m->file, at) == FR_OK) &&
             f_read(&m->file, to, n, &got) == FR_OK && got == n;
        if (ok && t->swap)
            for (uint32_t k = 0; k < n; k += 2) {
                const uint8_t b = to[k];
                to[k] = to[k + 1];
                to[k + 1] = b;
            }
    }
    if (!ok) memset(to, 0, n);          /* a gap, or the card cannot be read */
    return n;
}

void cdaudio_service(void)
{
    if (!running) return;
    const uint32_t room = RING - (head - tail);
    if (next_lba >= end_lba) {
        if (head == tail) {
            halt();
            cdaudio_active = false;
            file_track = -1;
        }
        return;
    }
    /* Many sectors in a row, then a pause: the card is quicker that way */
    if (room >= RING / 4u) filling = true;
    else if (room < 2u * AT_ONCE / 4u) filling = false;
    if (!filling) return;

    const uint16_t to_come = sdcard_to_come;
    sdcard_to_come = room * 4u > 2u * AT_ONCE ? (uint16_t)((room * 4u - AT_ONCE) / 512u) : 0;
    uint32_t n = (RING - head % RING) * 4u;
    n = read_some((uint8_t *)&m->ring[head % RING], n < AT_ONCE ? n : AT_ONCE);
    sdcard_to_come = to_come;
    next_byte += n;
    next_lba += next_byte / SECTOR_RAW;
    next_byte %= SECTOR_RAW;
    __dmb();
    head += n / 4u;
}

void __not_in_flash_func(cdaudio_mix)(int *left, int *right)
{
    mixing = true;
    __dmb();
    if (running && head != tail) {
        const uint32_t s = m->ring[tail % RING];
        const int v[2] = { (int16_t)s, (int16_t)(s >> 16) };
        *left += v[from_channel[0]] * (int)gain[0] >> 8;
        *right += v[from_channel[1]] * (int)gain[1] >> 8;
        __dmb();
        ++tail;
    }
    __dmb();
    mixing = false;
}
