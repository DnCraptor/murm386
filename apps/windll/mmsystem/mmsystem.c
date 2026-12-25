/*
 * mmsystem.c - MMSYSTEM.DLL, WINN's multimedia system. Win16 waveOut
 * and midiOut use installed native drivers (wave.c / midi.c). Wave input
 * remains unsupported; sndPlaySound/PlaySound are snd.c's; Win16 MCI MIDI lives in
 * mci.c. The multimedia timer (timeGetTime, timeSetEvent: its procedure called as its
 * task takes its messages, as a timer's, as often as its period went by
 * since, ten times at most) and mmio's files (unbuffered: RIFF chunks
 * found, made). A native DLL (ddi/windll.h): its functions for native
 * callers, and Win16 programs' calls of them.
 *
 * Its timers and mmio's handles are its own, by task; a task's go at its
 * end.
 *
 * Copyright (c) 2026 murm386 contributors. MIT License.
 */
#include <stdlib.h>
#include <string.h>
#include "windows.h"
#include "mmsystem.h"
#include "windll.h"

/* Win16 waveOut lives in wave.c, behind installed native wave drivers. */
int winn_wave_ne_call(win_dll_call *c, uint16_t ordinal, uint32_t *value);
void winn_wave_task_end(uint16_t task);
void winn_wave_term(void);
void winn_wave_service(void);
UINT WINAPI winn_wave_num(void);
/* Win16 midiOut lives in midi.c, behind installed native MIDI drivers. */
int winn_midi_ne_call(win_dll_call *c, uint16_t ordinal, uint32_t *value);
void winn_midi_task_end(uint16_t task);
void winn_midi_term(void);
UINT WINAPI winn_midi_num(void);
/* Win16 MCI sequencer for standard MIDI files. */
int winn_mci_ne_call(win_dll_call *c, uint16_t ordinal, uint32_t *value);
uint32_t winn_mci_string(const char *cmd, char *result, unsigned cap, HWND h);
/* volume.c */
int winn_volume_ne_call(win_dll_call *c, uint16_t ordinal, uint32_t *value);
/* mixer.c */
int winn_mixer_ne_call(win_dll_call *c, uint16_t ordinal, uint32_t *value);
void winn_mixer_task_end(uint16_t task);
void winn_volume_flush(void);           /* volume.c */
void winn_mci_task_end(uint16_t task);
void winn_mci_term(void);

#define TIMERS      32
#define MMIOS       16
#define MMIO_HANDLE 0x6d00u

#define NE (__win_dll_ne)

static uint32_t rd32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static void wr32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}

static void wr16(uint8_t *p, unsigned v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
}

/* ---------------------------------------------------------------- no devices */

/* snd.c: sndPlaySound, PlaySound */
BOOL WINAPI winn_sndPlaySound(LPCSTR name, UINT flags);
BOOL WINAPI winn_PlaySound(LPCSTR name, HINSTANCE module, DWORD flags);
int winn_snd_ne_call(win_dll_call *c, uint16_t ordinal, uint32_t *value);
void winn_snd_task_end(uint16_t task);
void winn_snd_term(void);

static UINT WINAPI mmsystemGetVersion(void) { return 0x030a; }

static void WINAPI OutputDebugStr(LPCSTR s) { (void)s; }

static UINT WINAPI no_devices(void) { return 0; }

static const char *mm_error(DWORD e)
{
    switch (e) {
    case 0: return "The specified command was carried out.";
    case MMSYSERR_BADDEVICEID: return "The specified device ID is out of range for your system.";
    case MMSYSERR_INVALHANDLE: return "The specified device handle is invalid.";
    case MMSYSERR_NODRIVER: return "There is no driver installed on your system.";
    case MCIERR_DEVICE_NOT_INSTALLED:
        return "The specified device is not installed on the system.";
    case 263: return "The specified MCI device name is invalid.";
    case 264: return "Not enough memory to open the MIDI file.";
    case 273: return "A required MCI parameter is missing.";
    case 274: return "This MCI command is not supported.";
    case 275: return "The specified media file was not found.";
    case 276: return "The MCI device is not ready.";
    case 293: return "The specified MCI time format is not supported.";
    case 296: return "The media file is invalid or uses an unsupported format.";
    default: return "An unknown error has occurred.";
    }
}

static MMRESULT WINAPI error_text(UINT e, LPSTR out, UINT cap)
{
    if (out && cap)
        lstrcpyn(out, mm_error(e), (int)cap);
    return 0;
}

static DWORD WINAPI mciSendCommand(UINT id, UINT msg, DWORD flags, DWORD params)
{
    (void)id; (void)msg; (void)flags; (void)params;
    return MCIERR_DEVICE_NOT_INSTALLED;
}

static DWORD WINAPI mciSendString(LPCSTR cmd, LPSTR ret, UINT cap, HWND h)
{
    if (ret && cap)
        ret[0] = 0;
    return winn_mci_string(cmd, ret, cap, h);
}

static BOOL WINAPI mciGetErrorString(DWORD e, LPSTR out, UINT cap)
{
    if (out && cap)
        lstrcpyn(out, mm_error(e), (int)cap);
    return TRUE;
}

/* ---------------------------------------------------------------- the timer */

static struct {
    int used;
    HTASK task;
    UINT id;
    LPTIMECALLBACK native;
    uint32_t proc;                      /* a Win16 program's */
    DWORD user, next;
    UINT delay;
    int once;
} timers[TIMERS];

static void call_timer(int i)
{
    UINT id = timers[i].id;
    DWORD user = timers[i].user;
    if (timers[i].native) {
        timers[i].native(id, 0, user, 0, 0);
    } else if (NE && NE->size >= WIN_DLL_NE_BASE_SIZE && NE->call) {
        /* (UINT id, UINT msg, DWORD user, DWORD, DWORD) */
        const uint16_t w[8] = { (uint16_t)id, 0, (uint16_t)(user >> 16), (uint16_t)user,
                                0, 0, 0, 0 };
        NE->call((uint16_t)timers[i].task, timers[i].proc, w, 8);
    }
}

/* timeSetEvent's procedure: as often as its period went by since the last
 * time (the timer's message comes late when the task was busy; Windows
 * calls it from the timer's interrupt), ten times at most */
static void CALLBACK timer_proc(HWND h, UINT msg, UINT id, DWORD time)
{
    (void)h; (void)msg; (void)time;
    HTASK t = GetCurrentTask();
    for (int i = 0; i < TIMERS; i++) {
        if (!timers[i].used || timers[i].id != id || timers[i].task != t)
            continue;
        DWORD now = GetTickCount();
        unsigned times = 1;
        if (timers[i].once) {
            KillTimer(0, id);
            timers[i].used = 0;
        } else {
            DWORD late = (int32_t)(now - timers[i].next) > 0 ? now - timers[i].next : 0;
            times += late / timers[i].delay;
            if (times > 10)
                times = 10;
            timers[i].next += times * timers[i].delay;
            if ((int32_t)(now - timers[i].next) > 0)
                timers[i].next = now;       /* more than ten: from now on */
        }
        for (unsigned k = 0; k < times; k++) {
            if (k && (!timers[i].used || timers[i].id != id))
                break;                      /* timeKillEvent in it */
            call_timer(i);
        }
        return;
    }
}

static UINT set_event(UINT delay, LPTIMECALLBACK native, uint32_t proc, DWORD user, UINT flags)
{
    int i = 0;
    while (i < TIMERS && timers[i].used)
        i++;
    if (i == TIMERS || (!native && !proc))
        return 0;
    UINT id = SetTimer(0, 0, delay ? delay : 1, timer_proc);
    if (!id)
        return 0;
    timers[i].used = 1;
    timers[i].task = GetCurrentTask();
    timers[i].id = id;
    timers[i].native = native;
    timers[i].proc = proc;
    timers[i].user = user;
    timers[i].delay = delay ? delay : 1;
    timers[i].next = GetTickCount() + timers[i].delay;
    timers[i].once = !(flags & TIME_PERIODIC);
    return id;
}

static UINT WINAPI timeSetEvent(UINT delay, UINT resolution, LPTIMECALLBACK proc, DWORD user,
                                UINT flags)
{
    (void)resolution;
    return set_event(delay, proc, 0, user, flags);
}

static MMRESULT WINAPI timeKillEvent(UINT id)
{
    MMRESULT r = MMSYSERR_INVALPARAM;
    for (int i = 0; i < TIMERS; i++)
        if (timers[i].used && timers[i].id == id) {
            KillTimer(0, id);
            timers[i].used = 0;
            r = 0;
        }
    return r;
}

static DWORD WINAPI timeGetTime(void) { return GetTickCount(); }

static MMRESULT WINAPI timeGetSystemTime(LPMMTIME t, UINT size)
{
    if (t && size >= sizeof(MMTIME)) {
        t->wType = TIME_MS;
        t->ms = GetTickCount();
    }
    return 0;
}

static MMRESULT WINAPI timeGetDevCaps(LPTIMECAPS c, UINT size)
{
    if (c && size >= sizeof(TIMECAPS)) {
        c->wPeriodMin = 1;
        c->wPeriodMax = 0xffff;
    }
    return 0;
}

static MMRESULT WINAPI time_period(UINT ms) { (void)ms; return 0; }

/* ---------------------------------------------------------------- mmio */

typedef struct {
    int used;
    HTASK task;
    HFILE f;
    uint32_t buffer, capacity, position, length, growth;
    UINT mode;
} mmio_file;

static mmio_file mmios[MMIOS];

static mmio_file *mmio_file_of(HMMIO h)
{
    unsigned i = (unsigned)h - MMIO_HANDLE;
    if (i >= MMIOS || !mmios[i].used)
        return NULL;
    mmio_file *file = &mmios[i];
    return !file->buffer || file->task == GetCurrentTask() ? file : NULL;
}

static mmio_file *mmio_alloc(void)
{
    for (int i = 0; i < MMIOS; i++)
        if (!mmios[i].used)
            return &mmios[i];
    return NULL;
}

static HMMIO mmio_handle(const mmio_file *file)
{
    return (HMMIO)(MMIO_HANDLE + (file - mmios));
}

/* Win16 huge pointers carry into the next selector, eight bytes apart. */
static uint32_t mmio_huge_at(uint32_t buffer, uint32_t offset)
{
    uint32_t linear = (uint16_t)buffer + offset;
    uint32_t selector = (buffer >> 16) + ((linear >> 16) << 3);
    return selector <= UINT16_MAX ? (selector << 16) | (uint16_t)linear : 0;
}

static HMMIO mmio_open_memory(const BYTE *info, DWORD flags)
{
    /* Win16 MMIOINFO gives the MEM procedure a caller-owned buffer. */
    uint32_t capacity = rd32(info + 16), buffer = rd32(info + 20);
    WORD task = (WORD)GetCurrentTask();
    UINT mode = flags & 3u;
    if (!capacity || capacity > INT32_MAX || !(buffer >> 16) ||
        mode > MMIO_READWRITE || (flags & (MMIO_PARSE | MMIO_DELETE | MMIO_EXIST)) ||
        (NE->size >= offsetof(win_dll_ne, task_message) && NE->task_flat && NE->task_flat(task)))
        return 0;
    mmio_file *file = mmio_alloc();
    if (!file)
        return 0;
    *file = (mmio_file){ .used = 1, .task = task, .buffer = buffer,
                         .capacity = capacity, .mode = mode, .growth = rd32(info + 44),
                         .length = (flags & MMIO_CREATE) || mode == MMIO_WRITE ? 0 : capacity };
    return mmio_handle(file);
}

static LONG mmio_memory_transfer(mmio_file *file, void *buffer, uint32_t count, BOOL write)
{
    if (write ? file->mode == MMIO_READ : file->mode == MMIO_WRITE)
        return -1;
    if (write && count > file->capacity - file->position) {
        if (!file->growth || (uint16_t)file->buffer || NE->size < sizeof(*NE) ||
            !NE->task_global_resize)
            return -1;
        uint64_t extra = count - (file->capacity - file->position);
        uint64_t capacity = file->capacity + ((extra + file->growth - 1) / file->growth) * file->growth;
        if (capacity > INT32_MAX ||
            !NE->task_global_resize((WORD)file->task, (WORD)(file->buffer >> 16), (uint32_t)capacity))
            return -1;
        file->capacity = (uint32_t)capacity;
    }
    uint32_t end = write ? file->capacity : file->length;
    if (file->position >= end)
        return write && count ? -1 : 0;
    if (count > end - file->position)
        count = end - file->position;
    BYTE *bytes = buffer;
    uint32_t done = 0;
    while (done < count) {
        uint32_t far = mmio_huge_at(file->buffer, file->position);
        uint32_t chunk = 0x10000u - (uint16_t)far;
        if (chunk > count - done)
            chunk = count - done;
        if (!far || !(write ? NE->task_write((WORD)file->task, far, bytes + done, chunk) :
                              NE->task_read((WORD)file->task, far, bytes + done, chunk)))
            return done ? (LONG)done : -1;
        file->position += chunk;
        done += chunk;
        if (write && file->length < file->position)
            file->length = file->position;
    }
    return (LONG)done;
}

static HMMIO WINAPI mmioOpen(LPSTR name, LPMMIOINFO info, DWORD flags)
{
    UINT err = MMIOERR_FILENOTFOUND;
    HMMIO h = 0;
    if (info && (info->fccIOProc || info->pIOProc)) {
        err = MMIOERR_CANNOTOPEN;               /* an I/O procedure, memory: not WINN's */
    } else if (!name) {
        err = MMIOERR_CANNOTOPEN;
    } else if (flags & MMIO_PARSE) {
        h = 1;
    } else if (flags & MMIO_DELETE) {
        h = (HMMIO)DeleteFileN(name);
    } else if (flags & MMIO_EXIST) {
        HFILE f = _lopen(name, OF_READ);
        if (f != HFILE_ERROR)
            _lclose(f);
        h = f != HFILE_ERROR;
    } else {
        mmio_file *file = mmio_alloc();
        HFILE f = HFILE_ERROR;
        if (file && (flags & MMIO_CREATE)) {
            f = _lcreat(name, 0);
            if (f != HFILE_ERROR && (flags & 3) != OF_WRITE) {
                _lclose(f);
                f = _lopen(name, (int)(flags & 3));
            }
            err = MMIOERR_CANNOTOPEN;
        } else if (file) {
            f = _lopen(name, (int)(flags & 3));
        }
        if (f != HFILE_ERROR) {
            *file = (mmio_file){ .used = 1, .task = GetCurrentTask(), .f = f };
            h = mmio_handle(file);
        }
    }
    if (info)
        info->wErrorRet = h ? 0 : err;
    return h;
}

static MMRESULT WINAPI mmioClose(HMMIO h, UINT flags)
{
    (void)flags;
    mmio_file *file = mmio_file_of(h);
    if (!file)
        return MMSYSERR_INVALHANDLE;
    if (!file->buffer)
        _lclose(file->f);
    file->used = 0;
    return 0;
}

static LONG WINAPI mmioRead(HMMIO h, char *buf, LONG n)
{
    mmio_file *file = mmio_file_of(h);
    if (!file || n < 0)
        return -1;
    if (file->buffer)
        return mmio_memory_transfer(file, buf, (uint32_t)n, FALSE);
    UINT r = n ? _lread(file->f, buf, (UINT)n) : 0;
    return r == (UINT)HFILE_ERROR ? -1 : (LONG)r;
}

static LONG WINAPI mmioWrite(HMMIO h, const char *buf, LONG n)
{
    mmio_file *file = mmio_file_of(h);
    if (!file || n < 0)
        return -1;
    if (file->buffer)
        return mmio_memory_transfer(file, (void *)buf, (uint32_t)n, TRUE);
    UINT r = n ? _lwrite(file->f, buf, (UINT)n) : 0;
    return r == (UINT)HFILE_ERROR ? -1 : (LONG)r;
}

static LONG WINAPI mmioSeek(HMMIO h, LONG off, int origin)
{
    mmio_file *file = mmio_file_of(h);
    if (!file)
        return -1;
    if (!file->buffer)
        return _llseek(file->f, off, origin);
    if (origin < 0 || origin > 2)
        return -1;
    int64_t base = origin == 0 ? 0 : origin == 1 ? file->position : file->length;
    int64_t position = base + off;
    if (position < 0 || position > file->capacity)
        return -1;
    file->position = (uint32_t)position;
    return (LONG)position;
}

static MMRESULT WINAPI mmioFlush(HMMIO h, UINT flags) { (void)h; (void)flags; return 0; }

static MMRESULT WINAPI mmioSetBuffer(HMMIO h, LPSTR buf, LONG n, UINT flags)
{
    (void)h; (void)flags;
    return buf || n ? MMIOERR_UNBUFFERED : 0;   /* unbuffered it stays */
}

static FOURCC WINAPI mmioStringToFOURCC(LPCSTR s, UINT flags)
{
    uint8_t c[4] = { ' ', ' ', ' ', ' ' };
    for (int i = 0; s && i < 4 && s[i]; i++)
        c[i] = (uint8_t)((flags & MMIO_TOUPPER) && s[i] >= 'a' && s[i] <= 'z' ? s[i] - 32 : s[i]);
    return rd32(c);
}

static MMRESULT WINAPI mmioRename(LPCSTR from, LPCSTR to, LPMMIOINFO info, DWORD flags)
{
    (void)info; (void)flags;
    return from && to && MoveFileN(from, to) ? 0 : MMIOERR_FILENOTFOUND;
}

/* the next chunk (of the parent's, when there is one) that is the one
 * looked for: the file at its data */
static MMRESULT WINAPI mmioDescend(HMMIO h, LPMMCKINFO ck, const MMCKINFO *parent, UINT flags)
{
    if (!mmio_file_of(h))
        return MMSYSERR_INVALHANDLE;
    if (!ck)
        return MMIOERR_CANNOTREAD;
    DWORD end = parent ? parent->dwDataOffset + parent->cksize : 0xffffffffu;
    FOURCC want_id = ck->ckid, want_type = ck->fccType;
    for (;;) {
        LONG at = mmioSeek(h, 0, 1);
        uint8_t hd[12];
        if (at < 0 || (DWORD)at + 8 > end || mmioRead(h, (char *)hd, 8) != 8)
            return MMIOERR_CHUNKNOTFOUND;
        FOURCC id = rd32(hd), type = 0;
        DWORD size = rd32(hd + 4);
        int list = id == mmioFOURCC('R', 'I', 'F', 'F') || id == mmioFOURCC('L', 'I', 'S', 'T');
        if (list && mmioRead(h, (char *)hd + 8, 4) == 4)
            type = rd32(hd + 8);
        int match = (flags & MMIO_FINDCHUNK) ? id == want_id
                  : (flags & MMIO_FINDRIFF) ? id == mmioFOURCC('R', 'I', 'F', 'F') && type == want_type
                  : (flags & MMIO_FINDLIST) ? id == mmioFOURCC('L', 'I', 'S', 'T') && type == want_type
                  : 1;
        if (match) {
            ck->ckid = id;
            ck->cksize = size;
            ck->fccType = type;
            ck->dwDataOffset = (DWORD)at + 8;
            ck->dwFlags = 0;
            return 0;
        }
        if (mmioSeek(h, at + 8 + (LONG)((size + 1) & ~1u), 0) < 0)
            return MMIOERR_CANNOTSEEK;
    }
}

/* after the chunk; one made here gets its size */
static MMRESULT WINAPI mmioAscend(HMMIO h, LPMMCKINFO ck, UINT flags)
{
    (void)flags;
    if (!mmio_file_of(h))
        return MMSYSERR_INVALHANDLE;
    if (!ck)
        return MMIOERR_CANNOTREAD;
    DWORD data = ck->dwDataOffset, size = ck->cksize;
    if (ck->dwFlags & MMIO_DIRTY) {
        LONG at = mmioSeek(h, 0, 1);
        if (at < 0 || (DWORD)at < data)
            return MMIOERR_CANNOTSEEK;
        size = (DWORD)at - data;
        uint8_t b[4];
        wr32(b, size);
        if ((size & 1) && mmioWrite(h, "", 1) != 1)
            return MMIOERR_CANNOTWRITE;
        if (mmioSeek(h, (LONG)data - 4, 0) < 0 || mmioWrite(h, (const char *)b, 4) != 4)
            return MMIOERR_CANNOTWRITE;
        ck->cksize = size;
        ck->dwFlags = 0;
    }
    return mmioSeek(h, (LONG)(data + ((size + 1) & ~1u)), 0) < 0 ? MMIOERR_CANNOTSEEK : 0;
}

static MMRESULT WINAPI mmioCreateChunk(HMMIO h, LPMMCKINFO ck, UINT flags)
{
    uint8_t hd[12];
    if (!mmio_file_of(h))
        return MMSYSERR_INVALHANDLE;
    if (!ck)
        return MMIOERR_CANNOTREAD;
    LONG at = mmioSeek(h, 0, 1);
    FOURCC id = (flags & MMIO_CREATERIFF) ? mmioFOURCC('R', 'I', 'F', 'F')
              : (flags & MMIO_CREATELIST) ? mmioFOURCC('L', 'I', 'S', 'T') : ck->ckid;
    UINT n = (flags & (MMIO_CREATERIFF | MMIO_CREATELIST)) ? 12 : 8;
    wr32(hd, id);
    wr32(hd + 4, ck->cksize);
    wr32(hd + 8, ck->fccType);
    if (at < 0 || mmioWrite(h, (const char *)hd, (LONG)n) != (LONG)n)
        return MMIOERR_CANNOTWRITE;
    ck->ckid = id;
    ck->dwDataOffset = (DWORD)at + 8;
    ck->dwFlags = MMIO_DIRTY;
    return 0;
}

/* ---------------------------------------------------------------- Win16 programs */

/* the most bytes from far on in its segment, of n */
static uint32_t in_segment(uint32_t far, uint32_t n)
{
    uint32_t room = 0x10000u - (uint16_t)far;
    return n < room ? n : room;
}

static void str_back(win_dll_call *c, uint32_t far, const char *s, unsigned cap)
{
    char tmp[256];
    if (!(far >> 16) || !cap)
        return;
    lstrcpyn(tmp, s, cap < sizeof(tmp) ? (int)cap : (int)sizeof(tmp));
    NE->write(c, far, tmp, (uint32_t)strlen(tmp) + 1);
}

static void put16(win_dll_call *c, uint32_t far, unsigned v)
{
    uint8_t b[2];
    wr16(b, v);
    if (far >> 16)
        NE->write(c, far, b, 2);
}

/* a Win16 MMCKINFO (20 bytes) and back */
static int ck_in(win_dll_call *c, uint32_t far, MMCKINFO *ck)
{
    uint8_t b[20];
    if (!(far >> 16) || !NE->read(c, far, b, 20))
        return 0;
    ck->ckid = rd32(b);
    ck->cksize = rd32(b + 4);
    ck->fccType = rd32(b + 8);
    ck->dwDataOffset = rd32(b + 12);
    ck->dwFlags = rd32(b + 16);
    return 1;
}

static void ck_out(win_dll_call *c, uint32_t far, const MMCKINFO *ck)
{
    uint8_t b[20];
    wr32(b, ck->ckid);
    wr32(b + 4, ck->cksize);
    wr32(b + 8, ck->fccType);
    wr32(b + 12, ck->dwDataOffset);
    wr32(b + 16, ck->dwFlags);
    NE->write(c, far, b, 20);
}

/* mmTaskSignal's signals, by task: mmTaskBlock waits for one */
static struct { HTASK task; unsigned n; } signals[8];

static int task_signal(HTASK t)
{
    if (!IsTask(t))
        return 0;
    for (unsigned i = 0; i < 8; i++)
        if (signals[i].task == t || !signals[i].task || !IsTask(signals[i].task)) {
            if (signals[i].task != t) {
                signals[i].task = t;
                signals[i].n = 0;
            }
            signals[i].n++;
            PostAppMessage(t, WM_NULL, 0, 0);      /* it wakes */
            return 1;
        }
    return 0;
}

static void task_block(HTASK t)
{
    if (t != GetCurrentTask())
        return;
    for (;;) {
        for (unsigned i = 0; i < 8; i++)
            if (signals[i].task == t && signals[i].n) {
                signals[i].n--;
                return;
            }
        WaitMessage();
        Yield();
    }
}

static int ne_call(win_dll_call *c, uint16_t o, uint32_t *v)
{
    char s1[128], s2[128];
    int wr = winn_volume_ne_call(c, o, v);
    if (wr != WINDLL_NONE)
        return wr;
    wr = winn_mixer_ne_call(c, o, v);
    if (wr != WINDLL_NONE)
        return wr;
    wr = winn_wave_ne_call(c, o, v);
    if (wr != WINDLL_NONE)
        return wr;
    wr = winn_midi_ne_call(c, o, v);
    if (wr != WINDLL_NONE)
        return wr;
    wr = winn_mci_ne_call(c, o, v);
    if (wr != WINDLL_NONE)
        return wr;
    wr = winn_snd_ne_call(c, o, v);
    if (wr != WINDLL_NONE)
        return wr;
    switch (o) {
    case 5:                             /* mmsystemGetVersion */
        *v = mmsystemGetVersion();
        return WINDLL_WORD;
    case 30:                            /* OutputDebugStr */
        *v = 0;
        return WINDLL_WORD;
    case 101: case 201: case 301: case 350: case 501:
        *v = 0;                         /* remaining GetNumDevs: none */
        return WINDLL_WORD;
    case 103: case 110: case 106:       /* joyGetPos(Ex), joySetCapture */
        *v = JOYERR_UNPLUGGED;
        return WINDLL_WORD;
    case 102: case 104: case 105: case 107: case 109:
        *v = MMSYSERR_NODRIVER;
        return WINDLL_WORD;
    case 203: case 303: case 403: case 503:     /* ...GetErrorText(UINT, LPSTR, UINT) */
        str_back(c, NE->arg32(c, 6), mm_error(NE->arg16(c, 10)), NE->arg16(c, 4));
        *v = 0;
        return WINDLL_WORD;
    case 202: case 302: case 351: case 502:     /* the capabilities */
    case 204: case 304: case 504:               /* opens */
    case 216: case 313: case 354: case 514:     /* by the device */
        if (o == 204 || o == 304 || o == 504)
            put16(c, NE->arg32(c, o == 504 ? 22 : 18), 0);    /* no handle */
        *v = MMSYSERR_BADDEVICEID;
        return o == 216 || o == 313 || o == 354 || o == 514 ? WINDLL_DWORD
                                                            : WINDLL_WORD;
    case 601: {                         /* timeGetSystemTime(MMTIME FAR *, UINT): TIME_MS */
        uint8_t t[6];
        wr16(t, TIME_MS);
        wr32(t + 2, GetTickCount());
        if (NE->arg16(c, 4) >= 6)
            NE->write(c, NE->arg32(c, 6), t, 6);
        *v = 0;
        return WINDLL_WORD;
    }
    case 602:                           /* timeSetEvent(delay, resolution, proc, DWORD, flags) */
        *v = set_event(NE->arg16(c, 16), NULL, NE->arg32(c, 10), NE->arg32(c, 6),
                       NE->arg16(c, 4));
        return WINDLL_WORD;
    case 603:                           /* timeKillEvent(UINT) */
        *v = timeKillEvent(NE->arg16(c, 4));
        return WINDLL_WORD;
    case 604: {                         /* timeGetDevCaps(TIMECAPS FAR *, UINT) */
        uint8_t t[4];
        wr16(t, 1);
        wr16(t + 2, 0xffff);
        if (NE->arg16(c, 4) >= 4)
            NE->write(c, NE->arg32(c, 6), t, 4);
        *v = 0;
        return WINDLL_WORD;
    }
    case 605: case 606:                 /* timeBeginPeriod, timeEndPeriod */
        *v = 0;
        return WINDLL_WORD;
    case 607:                           /* timeGetTime */
        *v = GetTickCount();
        return WINDLL_DWORD;
    case 706:                           /* mciGetErrorString(DWORD, LPSTR, UINT) */
        str_back(c, NE->arg32(c, 6), mm_error(NE->arg32(c, 10)), NE->arg16(c, 4));
        *v = 1;
        return WINDLL_WORD;
    case 707: case 708: case 710: case 711: case 712: case 713: case 714:
    case 715: case 716: case 717:
        *v = 0;
        return o == 708 || o == 716 ? WINDLL_DWORD : WINDLL_WORD;
    case 1100: case 1101: case 1102: case 1103:   /* installable drivers: none */
        *v = 0;
        return o == 1102 ? WINDLL_DWORD : WINDLL_WORD;
    case 6: case 1104: {                /* DriverProc, DrvDefDriverProc(DWORD, HDRVR, msg,
                                         * LPARAM, LPARAM): Windows' defaults */
        unsigned msg = NE->arg16(c, 12);
        *v = msg == 1 || msg == 2 || msg == 5 || msg == 6 ? 1u :    /* LOAD, ENABLE, DISABLE, FREE */
             msg == 9 || msg == 10 ? 2u : 0u;                       /* INSTALL, REMOVE: RESTART */
        return WINDLL_DWORD;
    }
    case 1:                             /* WEP */
        *v = 1;
        return WINDLL_WORD;
    case 8: case 32: case 33:           /* WMMMidiRunOnce, StackEnter, StackLeave */
        *v = 0;
        return WINDLL_WORD;
    case 31: {                          /* DriverCallback(DWORD callback, UINT flags, HDRVR,
                                         * UINT msg, DWORD user, DWORD p1, DWORD p2) */
        uint32_t cb = NE->arg32(c, 22), user = NE->arg32(c, 12);
        uint32_t p1 = NE->arg32(c, 8), p2 = NE->arg32(c, 4);
        unsigned type = NE->arg16(c, 20) & 7u, drv = NE->arg16(c, 18), msg = NE->arg16(c, 16);
        *v = 0;
        if (type == 1 && cb)            /* DCB_WINDOW */
            *v = PostMessage((HWND)(uint16_t)cb, msg, drv, (LPARAM)p1);
        else if (type == 2 && cb)       /* DCB_TASK */
            *v = PostAppMessage((HTASK)(uint16_t)cb, msg, drv, (LPARAM)p1);
        else if (type == 3 && cb && NE->call) {         /* DCB_FUNCTION */
            const uint16_t args[8] = { (uint16_t)drv, (uint16_t)msg,
                                       (uint16_t)(user >> 16), (uint16_t)user,
                                       (uint16_t)(p1 >> 16), (uint16_t)p1,
                                       (uint16_t)(p2 >> 16), (uint16_t)p2 };
            NE->call((uint16_t)GetCurrentTask(), cb, args, 8);
            *v = 1;
        }
        return WINDLL_WORD;
    }
    case 705:                           /* mciLoadCommandResource: WINN's devices' tables
                                         * only, MCI_NO_COMMAND_TABLE */
        *v = 0xffffu;
        return WINDLL_WORD;
    case 900:                           /* mmTaskCreate: TASKERR_NOTASKSUPPORT */
        *v = 1;
        return WINDLL_WORD;
    case 902:                           /* mmTaskBlock(HTASK): until signalled */
        task_block(NE->arg16(c, 4));
        *v = 0;
        return WINDLL_WORD;
    case 903:                           /* mmTaskSignal(HTASK) */
        *v = task_signal(NE->arg16(c, 4));
        return WINDLL_WORD;
    case 904:                           /* mmGetCurrentTask */
        *v = GetCurrentTask();
        return WINDLL_WORD;
    case 905:                           /* mmTaskYield */
        Yield();
        *v = 0;
        return WINDLL_WORD;
    case 1120:                          /* mmThreadCreate: no threads, MMSYSERR_NOTSUPPORTED */
        *v = 8;
        return WINDLL_WORD;
    case 1121: case 1122: case 1123: case 1124: case 1125: case 1150:
        *v = 0;                         /* no such thread; no property sheet */
        return WINDLL_WORD;
    case 1210: {                        /* mmioOpen(LPSTR, MMIOINFO FAR *, DWORD) */
        uint32_t info_far = NE->arg32(c, 8), name_far = NE->arg32(c, 12);
        MMIOINFO info;
        uint8_t mi[16];
        memset(&info, 0, sizeof(info));
        if ((info_far >> 16) && NE->read(c, info_far, mi, 16)) {
            info.fccIOProc = rd32(mi + 4);
            info.pIOProc = (void *)(uintptr_t)rd32(mi + 8);
        }
        DWORD flags = NE->arg32(c, 4);
        if (info.fccIOProc == mmioFOURCC('M', 'E', 'M', ' ') && !info.pIOProc) {
            BYTE buffer_info[48];
            *v = NE->read(c, info_far, buffer_info, sizeof(buffer_info)) ?
                mmio_open_memory(buffer_info, flags) : 0;
            put16(c, info_far + 12, *v ? 0 : MMIOERR_CANNOTOPEN);
            return WINDLL_WORD;
        }
        int named = (name_far >> 16) && NE->string(c, name_far, s1, sizeof(s1));
        *v = mmioOpen(named ? s1 : NULL, &info, flags);
        if (!*v && (info_far >> 16))
            put16(c, info_far + 12, info.wErrorRet);    /* wErrorRet */
        return WINDLL_WORD;
    }
    case 1211:                          /* mmioClose(HMMIO, UINT) */
        *v = mmioClose(NE->arg16(c, 6), NE->arg16(c, 4));
        return WINDLL_WORD;
    case 1212: case 1213: {             /* mmioRead, mmioWrite(HMMIO, HPSTR, LONG) */
        uint32_t buf = NE->arg32(c, 8), n = NE->arg32(c, 4);
        HMMIO h = NE->arg16(c, 12);
        *v = UINT32_MAX;
        if (!mmio_file_of(h) || (int32_t)n < 0)
            return WINDLL_DWORD;
        uint32_t capacity = n < 4096u ? n : 4096u;
        char *tmp = capacity ? (char *)malloc(capacity) : NULL;
        if (capacity && !tmp)
            return WINDLL_DWORD;
        WORD task = (WORD)GetCurrentTask();
        BOOL flat = NE->size >= offsetof(win_dll_ne, task_message) && NE->task_flat &&
                    NE->task_flat(task);
        uint32_t done = 0;
        LONG got = 0;
        while (done < n) {
            uint32_t far = flat ? buf + done : mmio_huge_at(buf, done);
            uint32_t count = n - done < capacity ? n - done : capacity;
            if (!flat)
                count = in_segment(far, count);
            got = -1;
            if (far && o == 1212) {
                got = mmioRead(h, tmp, (LONG)count);
                if (got > 0 && !NE->write(c, far, tmp, (uint32_t)got))
                    got = -1;
            } else if (far && NE->read(c, far, tmp, count)) {
                got = mmioWrite(h, tmp, (LONG)count);
            }
            if (got < 0)
                break;
            done += (uint32_t)got;
            if ((uint32_t)got != count)
                break;
        }
        *v = done || got >= 0 ? done : UINT32_MAX;
        free(tmp);
        return WINDLL_DWORD;
    }
    case 1214:                          /* mmioSeek(HMMIO, LONG, int) */
        *v = (uint32_t)mmioSeek(NE->arg16(c, 10), (LONG)NE->arg32(c, 6), (int16_t)NE->arg16(c, 4));
        return WINDLL_DWORD;
    case 1215: {                        /* mmioGetInfo(HMMIO, MMIOINFO FAR *, UINT) */
        uint8_t mi[66];
        HMMIO h = NE->arg16(c, 10);
        mmio_file *file = mmio_file_of(h);
        memset(mi, 0, sizeof(mi));
        wr16(mi + 64, h);
        *v = MMSYSERR_INVALHANDLE;
        if (file) {
            if (file->buffer) {
                wr32(mi + 4, mmioFOURCC('M', 'E', 'M', ' '));
                wr32(mi + 16, file->capacity);
                wr32(mi + 20, file->buffer);
                wr32(mi + 24, mmio_huge_at(file->buffer, file->position));
                wr32(mi + 28, mmio_huge_at(file->buffer, file->length));
                wr32(mi + 32, mmio_huge_at(file->buffer, file->capacity));
                wr32(mi + 44, file->growth);
            }
            NE->write(c, NE->arg32(c, 6), mi, sizeof(mi));
            *v = 0;
        }
        return WINDLL_WORD;
    }
    case 1216: case 1218:               /* mmioSetInfo, mmioFlush */
        *v = 0;
        return WINDLL_WORD;
    case 1217:                          /* mmioSetBuffer: unbuffered it stays */
        *v = NE->arg32(c, 10) || NE->arg32(c, 6) ? MMIOERR_UNBUFFERED : 0;
        return WINDLL_WORD;
    case 1219:                          /* mmioAdvance */
        *v = MMIOERR_UNBUFFERED;
        return WINDLL_WORD;
    case 1220: {                        /* mmioStringToFOURCC(LPCSTR, UINT) */
        uint32_t far = NE->arg32(c, 6);
        s1[0] = 0;
        if (far >> 16)
            NE->string(c, far, s1, 5);
        *v = mmioStringToFOURCC(s1, NE->arg16(c, 4));
        return WINDLL_DWORD;
    }
    case 1221: case 1222:               /* mmioInstallIOProc, mmioSendMessage */
        *v = 0;
        return WINDLL_DWORD;
    case 1223: {                        /* mmioDescend(HMMIO, ck, parent, UINT) */
        MMCKINFO ck, parent;
        uint32_t ck_far = NE->arg32(c, 10), parent_far = NE->arg32(c, 6);
        if (!ck_in(c, ck_far, &ck) || ((parent_far >> 16) && !ck_in(c, parent_far, &parent))) {
            *v = MMIOERR_CANNOTREAD;
            return WINDLL_WORD;
        }
        *v = mmioDescend(NE->arg16(c, 14), &ck, (parent_far >> 16) ? &parent : NULL,
                         NE->arg16(c, 4));
        if (!*v)
            ck_out(c, ck_far, &ck);
        return WINDLL_WORD;
    }
    case 1224: case 1225: {             /* mmioAscend, mmioCreateChunk(HMMIO, ck, UINT) */
        MMCKINFO ck;
        uint32_t ck_far = NE->arg32(c, 6);
        if (!ck_in(c, ck_far, &ck)) {
            *v = MMIOERR_CANNOTREAD;
            return WINDLL_WORD;
        }
        HMMIO h = NE->arg16(c, 10);
        DWORD before = ck.dwFlags | ck.cksize;
        *v = o == 1224 ? mmioAscend(h, &ck, NE->arg16(c, 4)) : mmioCreateChunk(h, &ck, NE->arg16(c, 4));
        if (!*v && (o == 1225 || before != (ck.dwFlags | ck.cksize)))
            ck_out(c, ck_far, &ck);
        return WINDLL_WORD;
    }
    case 1226:                          /* mmioRename(old, new, info, flags) */
        *v = NE->string(c, NE->arg32(c, 16), s1, sizeof(s1)) &&
             NE->string(c, NE->arg32(c, 12), s2, sizeof(s2)) ? mmioRename(s1, s2, NULL, 0)
                                                              : MMIOERR_FILENOTFOUND;
        return WINDLL_WORD;
    }
    if ((o >= 205 && o <= 215) || (o >= 305 && o <= 312) || (o >= 352 && o <= 353) ||
        (o >= 405 && o <= 420) || (o >= 505 && o <= 513) || (o >= 803 && o <= 809)) {
        *v = MMSYSERR_INVALHANDLE;      /* a device's handle: there are none */
        return WINDLL_WORD;
    }
    return WINDLL_NONE;
}

/* a task ended: its timers, its mmio handles (its files are closed) */
static void task_end(uint16_t task)
{
    winn_snd_task_end(task);
    winn_mci_task_end(task);
    winn_mixer_task_end(task);
    winn_volume_flush();
    winn_wave_task_end(task);
    winn_midi_task_end(task);
    for (int i = 0; i < TIMERS; i++)
        if (timers[i].used && (uint16_t)timers[i].task == task) {
            KillTimer(0, timers[i].id);
            timers[i].used = 0;
        }
    for (int i = 0; i < MMIOS; i++)
        if (mmios[i].used && (uint16_t)mmios[i].task == task)
            mmios[i].used = 0;
}

static void term(void)
{
    winn_volume_flush();
    winn_snd_term();
    winn_mci_term();
    winn_wave_term();
    winn_midi_term();
    for (int i = 0; i < TIMERS; i++)
        if (timers[i].used)
            KillTimer(0, timers[i].id);
    memset(timers, 0, sizeof(timers));
    for (int i = 0; i < MMIOS; i++)
        if (mmios[i].used && !mmios[i].buffer)
            _lclose(mmios[i].f);
    memset(mmios, 0, sizeof(mmios));
}

static const win_dll_export exports[] = {
    { 1, 2, "WEP", NULL },
    { 2, 6, "sndPlaySound", (const void *)winn_sndPlaySound },
    { 3, 10, "PlaySound", (const void *)winn_PlaySound },
    { 5, 0, "mmsystemGetVersion", (const void *)mmsystemGetVersion },
    { 6, 16, "DriverProc", NULL },
    { 8, 0, "WMMMidiRunOnce", NULL },
    { 30, 4, "OutputDebugStr", (const void *)OutputDebugStr },
    { 31, 22, "DriverCallback", NULL },
    { 32, 0, "StackEnter", NULL },
    { 33, 0, "StackLeave", NULL },
    { 101, 0, "joyGetNumDevs", (const void *)no_devices },
    { 102, 8, "joyGetDevCaps", NULL },
    { 103, 6, "joyGetPos", NULL },
    { 104, 6, "joyGetThreshold", NULL },
    { 105, 2, "joyReleaseCapture", NULL },
    { 106, 8, "joySetCapture", NULL },
    { 107, 4, "joySetThreshold", NULL },
    { 109, 2, "joySetCalibration", NULL },
    { 110, 6, "joyGetPosEx", NULL },
    { 201, 0, "midiOutGetNumDevs", (const void *)winn_midi_num },
    { 202, 8, "midiOutGetDevCaps", NULL },
    { 203, 8, "midiOutGetErrorText", (const void *)error_text },
    { 204, 18, "midiOutOpen", NULL },
    { 205, 2, "midiOutClose", NULL },
    { 206, 8, "midiOutPrepareHeader", NULL },
    { 207, 8, "midiOutUnprepareHeader", NULL },
    { 208, 6, "midiOutShortMsg", NULL },
    { 209, 8, "midiOutLongMsg", NULL },
    { 210, 2, "midiOutReset", NULL },
    { 211, 6, "midiOutGetVolume", (const void *)midiOutGetVolume },
    { 212, 6, "midiOutSetVolume", (const void *)midiOutSetVolume },
    { 213, 10, "midiOutCachePatches", NULL },
    { 214, 10, "midiOutCacheDrumPatches", NULL },
    { 215, 6, "midiOutGetID", NULL },
    { 216, 12, "midiOutMessage", NULL },
    { 250, 10, "midiStreamProperty", NULL },
    { 251, 24, "midiStreamOpen", NULL },
    { 252, 2, "midiStreamClose", NULL },
    { 253, 8, "midiStreamPosition", NULL },
    { 254, 8, "midiStreamOut", NULL },
    { 255, 2, "midiStreamPause", NULL },
    { 256, 2, "midiStreamRestart", NULL },
    { 257, 2, "midiStreamStop", NULL },
    { 301, 0, "midiInGetNumDevs", (const void *)no_devices },
    { 302, 8, "midiInGetDevCaps", NULL },
    { 303, 8, "midiInGetErrorText", (const void *)error_text },
    { 304, 18, "midiInOpen", NULL },
    { 305, 2, "midiInClose", NULL },
    { 306, 8, "midiInPrepareHeader", NULL },
    { 307, 8, "midiInUnprepareHeader", NULL },
    { 308, 8, "midiInAddBuffer", NULL },
    { 309, 2, "midiInStart", NULL },
    { 310, 2, "midiInStop", NULL },
    { 311, 2, "midiInReset", NULL },
    { 312, 6, "midiInGetID", NULL },
    { 313, 12, "midiInMessage", NULL },
    { 350, 0, "auxGetNumDevs", (const void *)auxGetNumDevs },
    { 351, 8, "auxGetDevCaps", (const void *)auxGetDevCaps },
    { 352, 6, "auxGetVolume", (const void *)auxGetVolume },
    { 353, 6, "auxSetVolume", (const void *)auxSetVolume },
    { 354, 12, "auxOutMessage", NULL },
    { 401, 0, "waveOutGetNumDevs", (const void *)winn_wave_num },
    { 402, 8, "waveOutGetDevCaps", NULL },
    { 403, 8, "waveOutGetErrorText", (const void *)error_text },
    { 404, 22, "waveOutOpen", NULL },
    { 405, 2, "waveOutClose", NULL },
    { 406, 8, "waveOutPrepareHeader", NULL },
    { 407, 8, "waveOutUnprepareHeader", NULL },
    { 408, 8, "waveOutWrite", NULL },
    { 409, 2, "waveOutPause", NULL },
    { 410, 2, "waveOutRestart", NULL },
    { 411, 2, "waveOutReset", NULL },
    { 412, 8, "waveOutGetPosition", NULL },
    { 413, 6, "waveOutGetPitch", NULL },
    { 414, 6, "waveOutSetPitch", NULL },
    { 415, 6, "waveOutGetVolume", (const void *)waveOutGetVolume },
    { 416, 6, "waveOutSetVolume", (const void *)waveOutSetVolume },
    { 417, 6, "waveOutGetPlaybackRate", NULL },
    { 418, 6, "waveOutSetPlaybackRate", NULL },
    { 419, 2, "waveOutBreakLoop", NULL },
    { 420, 6, "waveOutGetID", NULL },
    { 421, 12, "waveOutMessage", NULL },
    { 501, 0, "waveInGetNumDevs", (const void *)no_devices },
    { 502, 8, "waveInGetDevCaps", NULL },
    { 503, 8, "waveInGetErrorText", (const void *)error_text },
    { 504, 22, "waveInOpen", NULL },
    { 505, 2, "waveInClose", NULL },
    { 506, 8, "waveInPrepareHeader", NULL },
    { 507, 8, "waveInUnprepareHeader", NULL },
    { 508, 8, "waveInAddBuffer", NULL },
    { 509, 2, "waveInStart", NULL },
    { 510, 2, "waveInStop", NULL },
    { 511, 2, "waveInReset", NULL },
    { 512, 8, "waveInGetPosition", NULL },
    { 513, 6, "waveInGetID", NULL },
    { 514, 12, "waveInMessage", NULL },
    { 601, 6, "timeGetSystemTime", (const void *)timeGetSystemTime },
    { 602, 14, "timeSetEvent", (const void *)timeSetEvent },
    { 603, 2, "timeKillEvent", (const void *)timeKillEvent },
    { 604, 6, "timeGetDevCaps", (const void *)timeGetDevCaps },
    { 605, 2, "timeBeginPeriod", (const void *)time_period },
    { 606, 2, "timeEndPeriod", (const void *)time_period },
    { 607, 0, "timeGetTime", (const void *)timeGetTime },
    { 701, 12, "mciSendCommand", (const void *)mciSendCommand },
    { 702, 12, "mciSendString", (const void *)mciSendString },
    { 703, 4, "mciGetDeviceID", NULL },
    { 705, 8, "mciLoadCommandResource", NULL },
    { 706, 10, "mciGetErrorString", (const void *)mciGetErrorString },
    { 707, 6, "mciSetDriverData", NULL },
    { 708, 2, "mciGetDriverData", NULL },
    { 710, 2, "mciDriverYield", NULL },
    { 711, 6, "mciDriverNotify", NULL },
    { 712, 4, "mciExecute", NULL },
    { 713, 2, "mciFreeCommandResource", NULL },
    { 714, 10, "mciSetYieldProc", NULL },
    { 715, 8, "mciGetDeviceIDFromElementID", NULL },
    { 716, 6, "mciGetYieldProc", NULL },
    { 717, 2, "mciGetCreatorTask", NULL },
    { 800, 0, "mixerGetNumDevs", (const void *)mixerGetNumDevs },
    { 801, 8, "mixerGetDevCaps", (const void *)mixerGetDevCaps },
    { 802, 18, "mixerOpen", (const void *)mixerOpen },
    { 803, 2, "mixerClose", (const void *)mixerClose },
    { 804, 12, "mixerMessage", (const void *)mixerMessage },
    { 805, 10, "mixerGetLineInfo", (const void *)mixerGetLineInfo },
    { 806, 10, "mixerGetID", (const void *)mixerGetID },
    { 807, 10, "mixerGetLineControls", (const void *)mixerGetLineControls },
    { 808, 10, "mixerGetControlDetails", (const void *)mixerGetControlDetails },
    { 809, 10, "mixerSetControlDetails", (const void *)mixerSetControlDetails },
    { 900, 12, "mmTaskCreate", NULL },
    { 902, 2, "mmTaskBlock", NULL },
    { 903, 2, "mmTaskSignal", NULL },
    { 904, 0, "mmGetCurrentTask", NULL },
    { 905, 0, "mmTaskYield", NULL },
    { 1100, 12, "DrvOpen", NULL },
    { 1101, 10, "DrvClose", NULL },
    { 1102, 12, "DrvSendMessage", NULL },
    { 1103, 2, "DrvGetModuleHandle", NULL },
    { 1104, 16, "DrvDefDriverProc", NULL },
    { 1120, 16, "mmThreadCreate", NULL },
    { 1121, 2, "mmThreadSignal", NULL },
    { 1122, 2, "mmThreadBlock", NULL },
    { 1123, 2, "mmThreadIsCurrent", NULL },
    { 1124, 2, "mmThreadIsValid", NULL },
    { 1125, 2, "mmThreadGetTask", NULL },
    { 1150, 14, "mmShowMMCPLPropertySheet", NULL },
    { 1210, 12, "mmioOpen", (const void *)mmioOpen },
    { 1211, 4, "mmioClose", (const void *)mmioClose },
    { 1212, 10, "mmioRead", (const void *)mmioRead },
    { 1213, 10, "mmioWrite", (const void *)mmioWrite },
    { 1214, 8, "mmioSeek", (const void *)mmioSeek },
    { 1215, 8, "mmioGetInfo", NULL },
    { 1216, 8, "mmioSetInfo", NULL },
    { 1217, 12, "mmioSetBuffer", (const void *)mmioSetBuffer },
    { 1218, 4, "mmioFlush", (const void *)mmioFlush },
    { 1219, 8, "mmioAdvance", NULL },
    { 1220, 6, "mmioStringToFOURCC", (const void *)mmioStringToFOURCC },
    { 1221, 12, "mmioInstallIOProc", NULL },
    { 1222, 12, "mmioSendMessage", NULL },
    { 1223, 12, "mmioDescend", (const void *)mmioDescend },
    { 1224, 8, "mmioAscend", (const void *)mmioAscend },
    { 1225, 8, "mmioCreateChunk", (const void *)mmioCreateChunk },
    { 1226, 16, "mmioRename", (const void *)mmioRename },
    /* Private native service; not a Win16 MMSYSTEM ordinal. */
    { 0, 0, "WinWaveService", (const void *)winn_wave_service },
};

static const win_dll_info info = {
    WINDLL_VERSION, sizeof(win_dll_info), "MMSYSTEM",
    exports, sizeof(exports) / sizeof(exports[0]), ne_call, task_end, term, NULL,
};

/* A turn of waiting for what plays: to the other tasks, then the system's
 * idle one. No message is taken: none has this number. */
void winn_wait_turn(void)
{
    MSG m;
    PeekMessage(&m, 0, 0x03ffu, 0x03ffu, PM_NOREMOVE);
}

const win_dll_info *WinDllInit(void) { return &info; }
