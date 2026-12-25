/*
 * pe_user.c - a Win32 program's windows: its window classes and dialogs,
 * whose procedures are its own code (win_pe_call), its messages, painting,
 * resources (menus, dialogs, strings, accelerators, icons, cursors,
 * bitmaps of its PE files) and the GDI functions with structures of
 * Win32's layout.
 *
 * WINN's USER is Windows 3.1's: its messages pack their parameters as
 * Win16's do (WM_COMMAND's control and code in lParam ...), its controls'
 * messages are WM_USER + n. A Win32 program's are converted both ways:
 * what WINN sends to its procedures, what it sends or hands on to WINN's.
 * A message whose lParam points to a structure gets a copy of it in the
 * program's layout on its stack (WM_CREATE's CREATESTRUCT ...); handed
 * back to DefWindowProc, the native one is used again.
 *
 * Copyright (c) 2026 murm386 contributors. MIT License.
 */
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#if defined(__arm__) || defined(__thumb__) || defined(WINN_NE_HOST)
#include "wincore.h"
#include "pe_w32.h"
#include "x86bridge.h"


void user_dialog_menu(HMENU menu);
extern int user_keyboard_layout(void);      /* user/keyboard.c */

/* Win16's messages WINN has no names for */
#define WM_MENUCHAR   0x0120

#define PE_LENT 8
#define PE_DIBS 16
#define PE_USERDATA 64
#define PE_ACCELS 8
#define PE_IMAGES 32
#define PE_CLIPS 4

typedef struct pe_user {
    struct pe_user *next;
    win_pe_ctx *ctx;
    HTASK task;
    struct {
        char name[64];
        uint32_t proc;
        uint32_t menu;              /* its menu: a number, */
        char menu_name[32];         /* or a name */
        int module;                 /* whose resources */
    } cls[PE_CLASSES];
    struct { HWND hwnd; uint32_t proc; WNDPROC old; } sub[PE_SUBCLASSED];
    struct { HWND hwnd; uint32_t proc, param; } dlg[PE_DIALOGS];
    uint32_t pending, pending_param;
    struct { HWND hwnd; UINT id; uint32_t proc; } timer[PE_TIMERS];
    struct { HWND hwnd; PAINTSTRUCT ps; uint32_t guest; } paint[PE_PAINTS];
    struct { HWND hwnd; uint32_t value; } userdata[PE_USERDATA];
    WNDPROC native[WIN_PE_NATIVE_PROCS];
    struct { uint32_t addr; void *native; UINT msg; } lent[PE_LENT];
    int lents;
    HACCEL accel[PE_ACCELS];
    /* WM_MDICREATE's structure being used: WINN's, the program's */
    const void *mdi_native;
    uint32_t mdi_guest;
    /* its DIB sections (CreateDIBSection, WinGCreateBitmap): the bitmap,
     * its bits in its memory, their format; the DC it is selected into */
    struct pe_dib { HBITMAP h; uint32_t bits; HDC dc; uint8_t info[40 + 1024]; } dib[PE_DIBS];
    struct { HANDLE h; uint8_t kind; int module; uint32_t id; char name[24]; } image[PE_IMAGES];
    struct { UINT fmt; uint32_t mem; } clip[PE_CLIPS];     /* GetClipboardData's copies */
} pe_user;

static pe_user *programs;
static void hooks_end(pe_user *u);

static pe_user *user_of(HTASK task)
{
    for (pe_user *u = programs; u; u = u->next)
        if (u->task == task)
            return u;
    return NULL;
}

void pe_user_start(win_pe_ctx *ctx)
{
    pe_user *u = (pe_user *)calloc(1, sizeof(pe_user));
    if (!u)
        return;
    u->ctx = ctx;
    u->task = ctx->task;
    u->next = programs;
    programs = u;
    ctx->user = u;
}

/* the printers' AbortProcs of the programs: the DC's, called on its task
 * (EndPage, QueryAbort) as BOOL WINAPI (HDC, int) */
#define PE_ABORTS 8

static struct {
    HDC dc;
    win_pe_ctx *c;
    uint32_t proc;
} pe_aborts[PE_ABORTS];

static BOOL CALLBACK pe_abortproc(HDC dc, int code)
{
    for (int i = 0; i < PE_ABORTS; i++)
        if (pe_aborts[i].dc == dc && pe_aborts[i].proc) {
            const uint32_t args[2] = { (uint32_t)(uintptr_t)dc, (uint32_t)code };
            return win_pe_call(pe_aborts[i].c, pe_aborts[i].proc, args, 2, NULL, 0, NULL) != 0;
        }
    return TRUE;
}

static int pe_set_abort(win_pe_ctx *c, HDC dc, uint32_t proc)
{
    int slot = -1;
    for (int i = 0; i < PE_ABORTS; i++) {
        if (pe_aborts[i].dc == dc)
            pe_aborts[i].dc = 0;
        if (!pe_aborts[i].dc && slot < 0)
            slot = i;
    }
    if (proc && slot < 0) {             /* full: the oldest goes */
        memmove(&pe_aborts[0], &pe_aborts[1], sizeof(pe_aborts[0]) * (PE_ABORTS - 1));
        slot = PE_ABORTS - 1;
    }
    if (proc) {
        pe_aborts[slot].dc = dc;
        pe_aborts[slot].c = c;
        pe_aborts[slot].proc = proc;
    }
    return SetAbortProc(dc, proc ? pe_abortproc : NULL);
}

void pe_user_end(win_pe_ctx *ctx)
{
    for (int i = 0; i < PE_ABORTS; i++)
        if (pe_aborts[i].c == ctx)
            pe_aborts[i].dc = 0, pe_aborts[i].proc = 0;
    for (pe_user **p = &programs; *p; p = &(*p)->next)
        if (*p == ctx->user) {
            pe_user *u = *p;
            *p = u->next;
            hooks_end(u);
            for (int i = 0; i < PE_ACCELS; i++)
                if (u->accel[i])
                    DestroyAcceleratorTableN(u->accel[i]);
            for (int i = 0; i < PE_IMAGES; i++)
                if (u->image[i].h && u->image[i].kind != 3)
                    DestroyIcon(u->image[i].h);
            for (int i = 0; i < PE_DIBS; i++)
                if (u->dib[i].h)
                    DeleteObject(u->dib[i].h);
            free(u);
            break;
        }
    ctx->user = NULL;
}

static int alive(pe_user *u)
{
    return u && !u->ctx->dead && !u->ctx->exited && !u->ctx->stopped;
}

void *win_pe_task_ctx(uint16_t task)
{
    pe_user *u = user_of((HTASK)task);
    return u && alive(u) ? u->ctx : NULL;
}


/* ---------------------------------------------------------------- native procedures */

/* a native window procedure as the program holds it: a thunk of its own
 * (CallWindowProc's, or called as it is) */
static uint32_t native_token(pe_user *u, WNDPROC p)
{
    if (!p)
        return 0;
    for (unsigned i = 0; i < WIN_PE_NATIVE_PROCS; i++)
        if (u->native[i] == p || !u->native[i]) {
            u->native[i] = p;
            return win_pe_thunk(u->ctx->img, (uint16_t)(WIN_PE_SERVICE_NATIVE + i), 16);
        }
    return 0;
}

/* the native procedure of a token, NULL if proc is the program's own */
static WNDPROC token_native(pe_user *u, uint32_t proc)
{
    win_pe_image *img = u->ctx->img;
    for (unsigned i = 0; i < img->thunks; i++) {
        uint16_t s = img->thunk_service[i];
        if (s >= WIN_PE_SERVICE_NATIVE && s < WIN_PE_SERVICE_NATIVE + WIN_PE_NATIVE_PROCS &&
            img->thunk_block[i / WIN_PE_THUNKS_PER_BLOCK] + 16u * (i % WIN_PE_THUNKS_PER_BLOCK) == proc)
            return u->native[s - WIN_PE_SERVICE_NATIVE];
    }
    return NULL;
}

/* ---------------------------------------------------------------- messages: the parameters */

/* the kind of control a window is (its class): its messages' numbers */
enum { CTL_NONE, CTL_BUTTON, CTL_EDIT, CTL_LISTBOX, CTL_COMBOBOX, CTL_STATIC, CTL_MDICLIENT };

int pe_track_pos;

static int ctl_kind(HWND h)
{
    char cls[16];
    if (!h || !GetClassName(h, cls, sizeof(cls)))
        return CTL_NONE;
    return !lstrcmpi(cls, "BUTTON") ? CTL_BUTTON : !lstrcmpi(cls, "EDIT") ? CTL_EDIT :
           !lstrcmpi(cls, "LISTBOX") || !lstrcmpi(cls, "COMBOLBOX") ? CTL_LISTBOX :
           !lstrcmpi(cls, "COMBOBOX") ? CTL_COMBOBOX : !lstrcmpi(cls, "STATIC") ? CTL_STATIC :
           !lstrcmpi(cls, "MDICLIENT") ? CTL_MDICLIENT : CTL_NONE;
}

/* Win32's numbers of a control's messages and Win16's (WM_USER + n) */
static UINT ctl_to_native(int kind, UINT msg)
{
    switch (kind) {
    case CTL_BUTTON: return msg >= 0xf0 && msg <= 0xf4 ? WM_USER + (msg - 0xf0) : msg;
    case CTL_EDIT: return msg >= 0xb0 && msg <= 0xd7 ? WM_USER + (msg - 0xb0) : msg;
    case CTL_LISTBOX: return msg >= 0x180 && msg <= 0x1a9 ? WM_USER + 1 + (msg - 0x180) : msg;
    case CTL_COMBOBOX: return msg >= 0x140 && msg <= 0x158 ? WM_USER + (msg - 0x140) : msg;
    case CTL_STATIC: return msg >= 0x170 && msg <= 0x173 ? WM_USER + (msg - 0x170) : msg;
    }
    return msg;
}

static UINT ctl_to_guest(int kind, UINT msg)
{
    if (msg < WM_USER)
        return msg;
    UINT n = msg - WM_USER;
    switch (kind) {
    case CTL_BUTTON: return n <= 4 ? 0xf0 + n : msg;
    case CTL_EDIT: return n <= 0x27 ? 0xb0 + n : msg;
    case CTL_LISTBOX: return n >= 1 && n <= 0x2a ? 0x180 + n - 1 : msg;
    case CTL_COMBOBOX: return n <= 0x18 ? 0x140 + n : msg;
    case CTL_STATIC: return n <= 3 ? 0x170 + n : msg;
    }
    return msg;
}

#define LO(x) ((uint32_t)(x) & 0xffffu)
#define HI(x) (((uint32_t)(x) >> 16) & 0xffffu)
#define LONG2(lo, hi) ((uint32_t)(LO(lo) | (uint32_t)(hi) << 16))

/* a native message as the program has it; kind the window's control kind */
static void to_guest(int kind, UINT *msg, uint32_t *wp, uint32_t *lp)
{
    uint32_t w = *wp, l = *lp;
    switch (*msg) {
    case WM_COMMAND: case WM_ACTIVATE: case WM_CHARTOITEM: case WM_VKEYTOITEM:
        *wp = LONG2(w, HI(l));
        *lp = LO(l);
        break;
    case WM_HSCROLL: case WM_VSCROLL:
        *wp = LONG2(w, LO(l));
        *lp = HI(l);
        if (LO(w) == SB_THUMBTRACK || LO(w) == SB_THUMBPOSITION)
            pe_track_pos = (int)(int16_t)LO(l);     /* GetScrollInfo's nTrackPos */
        break;
    case WM_MENUSELECT:                     /* a popup: its place in the menu, not its handle */
        if ((LO(l) & MF_POPUP) && LO(l) != 0xffff && !(LO(l) & MF_SYSMENU))
            for (int i = GetMenuItemCount((HMENU)HI(l)) - 1; i >= 0; i--)
                if (GetSubMenu((HMENU)HI(l), i) == (HMENU)LO(w)) {
                    w = (uint32_t)i;
                    break;
                }
        /* fall through */
    case WM_MENUCHAR:
        *wp = LONG2(w, LO(l));
        *lp = HI(l);
        break;
    case WM_MDIACTIVATE:                    /* a child: (deactivated, activated) */
        if (kind != CTL_MDICLIENT) {
            *wp = HI(l);
            *lp = LO(l);
        }
        break;
    case WM_MDISETMENU:                     /* (frame's menu, Window menu) */
        *wp = LO(l);
        *lp = HI(l);
        break;
    case WM_PARENTNOTIFY:
        if (LO(w) == WM_CREATE || LO(w) == WM_DESTROY) {
            *wp = LONG2(w, HI(l));
            *lp = LO(l);
        }
        break;
    case WM_CTLCOLOR:
        *msg = 0x132u + (HI(l) <= 6 ? HI(l) : 0);
        *lp = LO(l);
        break;
    default:
        *msg = ctl_to_guest(kind, *msg);
        if (kind == CTL_EDIT && *msg == 0xb1) {         /* EM_SETSEL: start, end */
            *wp = LO(l);
            *lp = HI(l);
        } else if (kind == CTL_EDIT && *msg == 0xb6) {  /* EM_LINESCROLL: cx, cy */
            *wp = HI(l);
            *lp = (uint32_t)(int32_t)(int16_t)LO(l);
        }
        break;
    }
}

/* the program's message as WINN's takes it */
static void to_native(int kind, UINT *msg, uint32_t *wp, uint32_t *lp)
{
    uint32_t w = *wp, l = *lp;
    switch (*msg) {
    case WM_COMMAND: case WM_ACTIVATE: case WM_CHARTOITEM: case WM_VKEYTOITEM:
        *wp = LO(w);
        *lp = LONG2(l, HI(w));
        break;
    case WM_HSCROLL: case WM_VSCROLL: case WM_MENUSELECT: case WM_MENUCHAR:
        *wp = LO(w);
        *lp = LONG2(HI(w), l);
        break;
    case WM_PARENTNOTIFY:
        if (LO(w) == WM_CREATE || LO(w) == WM_DESTROY) {
            *wp = LO(w);
            *lp = LONG2(l, HI(w));
        }
        break;
    case WM_MDIACTIVATE:
        *wp = LO(w);
        *lp = kind == CTL_MDICLIENT ? 0 : LONG2(l, w);  /* send_native: wParam */
        break;
    case WM_MDISETMENU:
        *wp = 1;
        *lp = LONG2(w, l);
        break;
    default:
        if (*msg >= 0x132 && *msg <= 0x138) {           /* WM_CTLCOLOR* */
            *lp = LONG2(l, *msg - 0x132u);
            *msg = WM_CTLCOLOR;
            break;
        }
        if (kind == CTL_EDIT && *msg == 0xb1) {
            *wp = 0;
            *lp = LONG2(w, l);
        } else if (kind == CTL_EDIT && *msg == 0xb6) {
            *wp = 0;
            *lp = LONG2(l, w);
        }
        *msg = ctl_to_native(kind, *msg);
        break;
    }
}

/* ---------------------------------------------------------------- messages: pointers */

/* Win32's CREATESTRUCT (48 bytes), its strings after it */
static uint32_t create_to_guest(pe_user *u, const CREATESTRUCT *cs, uint32_t at, uint8_t *g,
                                uint32_t cap)
{
    memset(g, 0, 48);
    pe_wr32(g, cs->lpCreateParams && cs->lpCreateParams == u->mdi_native ? u->mdi_guest :
               (uint32_t)(uintptr_t)cs->lpCreateParams);
    pe_wr32(g + 4, cs->hInstance == (HINSTANCE)u->task ? u->ctx->img->mod[0].base : cs->hInstance);
    pe_wr32(g + 8, cs->hMenu);
    pe_wr32(g + 12, cs->hwndParent);
    pe_wr32(g + 16, (uint32_t)cs->cy);
    pe_wr32(g + 20, (uint32_t)cs->cx);
    pe_wr32(g + 24, (uint32_t)cs->y);
    pe_wr32(g + 28, (uint32_t)cs->x);
    pe_wr32(g + 32, (uint32_t)cs->style);
    pe_wr32(g + 44, cs->dwExStyle);
    uint32_t n = 48;
    const char *s[2] = { cs->lpszName, cs->lpszClass };
    for (int i = 0; i < 2; i++) {
        if (i == 1 && (uintptr_t)s[i] < 0x10000u) {
            pe_wr32(g + 40, (uint32_t)(uintptr_t)s[i]);     /* an atom */
            continue;
        }
        size_t len = s[i] ? strlen(s[i]) : 0;
        if (len > cap - n - 1)
            len = cap - n - 1;
        if (len)
            memcpy(g + n, s[i], len);
        g[n + len] = 0;
        pe_wr32(g + (i ? 40 : 36), at + n);
        n += (uint32_t)len + 1;
    }
    return (n + 3) & ~3u;
}

/* WINDOWPOS: hwnd, hwndInsertAfter, x, y, cx, cy, flags */
static void windowpos(WINDOWPOS *n, uint8_t *g, int out)
{
    if (out) {
        pe_wr32(g, n->hwnd);
        pe_wr32(g + 4, n->hwndInsertAfter);
        pe_wr32(g + 8, (uint32_t)n->x);
        pe_wr32(g + 12, (uint32_t)n->y);
        pe_wr32(g + 16, (uint32_t)n->cx);
        pe_wr32(g + 20, (uint32_t)n->cy);
        pe_wr32(g + 24, n->flags);
    } else {
        n->hwnd = (HWND)pe_rd32(g);
        n->hwndInsertAfter = (HWND)pe_rd32(g + 4);
        n->x = (int)pe_rd32(g + 8);
        n->y = (int)pe_rd32(g + 12);
        n->cx = (int)pe_rd32(g + 16);
        n->cy = (int)pe_rd32(g + 20);
        n->flags = pe_rd32(g + 24);
    }
}

/* DRAWITEMSTRUCT: CtlType, CtlID, itemID, itemAction, itemState, hwndItem,
 * hDC, rcItem, itemData */
static void drawitem(const DRAWITEMSTRUCT *d, uint8_t *g)
{
    pe_wr32(g, d->CtlType);
    pe_wr32(g + 4, d->CtlID);
    pe_wr32(g + 8, d->itemID);
    pe_wr32(g + 12, d->itemAction);
    pe_wr32(g + 16, d->itemState);
    pe_wr32(g + 20, d->hwndItem);
    pe_wr32(g + 24, d->hDC);
    memcpy(g + 28, &d->rcItem, 16);
    pe_wr32(g + 44, d->itemData);
}

/* memory of the program's own (its buffer, its string): its address, 0 */
static uint32_t own_memory(win_pe_ctx *c, const void *p)
{
    uint32_t at = win_pe_addr(c->img, p);
    return p && win_pe_mem_of(c->img, at) ? at : 0;
}

/* The program's window (dialog, subclass) procedure proc with a native
 * message: its parameters as Win32 has them, a copy where lParam points
 * to a structure it reads or fills. */
static LRESULT message(pe_user *u, uint32_t proc, HWND h, UINT msg, WPARAM wp, LPARAM lp)
{
    win_pe_ctx *c = u->ctx;
    WNDPROC native = token_native(u, proc);
    if (native)
        return CallWindowProc(native, h, msg, wp, lp);
    UINT m = msg;
    uint32_t w = (uint32_t)wp, l = (uint32_t)lp;
    to_guest(ctl_kind(h), &m, &w, &l);
    uint8_t blob[256];
    uint32_t len = 0, at = 0, big = 0;
    int lend = 0;
    void *nat = (void *)(uintptr_t)lp;
    switch (msg) {
    case WM_CREATE: case WM_NCCREATE:
        if (!lp)
            break;
        at = win_pe_blob(c, sizeof(blob));
        len = create_to_guest(u, (const CREATESTRUCT *)nat, at, blob, sizeof(blob));
        lend = 1;
        break;
    case WM_GETMINMAXINFO:
        if (lp)
            memcpy(blob, nat, len = sizeof(MINMAXINFO));
        break;
    case WM_NCCALCSIZE:                     /* NCCALCSIZE_PARAMS: three RECTs, a WINDOWPOS */
        if (lp) {
            memset(blob, 0, sizeof(blob));
            memcpy(blob, nat, len = sizeof(RECT));
            if (wp) {
                memcpy(blob + 16, blob, 16);
                memcpy(blob + 32, blob, 16);
                len = 80;
                pe_wr32(blob + 48, win_pe_blob(c, len) + 52u);
                pe_wr32(blob + 52, h);
                pe_wr32(blob + 60, pe_rd32(blob));
                pe_wr32(blob + 64, pe_rd32(blob + 4));
                pe_wr32(blob + 68, pe_rd32(blob + 8) - pe_rd32(blob));
                pe_wr32(blob + 72, pe_rd32(blob + 12) - pe_rd32(blob + 4));
            }
            lend = 1;
        }
        break;
    case WM_WINDOWPOSCHANGING: case WM_WINDOWPOSCHANGED:
        if (lp) {
            windowpos((WINDOWPOS *)nat, blob, 1);
            len = 28;
            lend = 1;
        }
        break;
    case WM_DRAWITEM:
        if (lp) {
            drawitem((const DRAWITEMSTRUCT *)nat, blob);
            len = 48;
            lend = 1;
        }
        break;
    case WM_MEASUREITEM:                    /* six dwords, as WINN's */
        if (lp) {
            memcpy(blob, nat, len = sizeof(MEASUREITEMSTRUCT));
            lend = 1;
        }
        break;
    case WM_DELETEITEM:
        if (lp) {
            const DELETEITEMSTRUCT *d = (const DELETEITEMSTRUCT *)nat;
            const uint32_t v[5] = { d->CtlType, d->CtlID, d->itemID, d->hwndItem, d->itemData };
            memcpy(blob, v, len = sizeof(v));
            lend = 1;
        }
        break;
    case WM_COMPAREITEM:                    /* and the locale to compare for */
        if (lp) {
            const COMPAREITEMSTRUCT *ci = (const COMPAREITEMSTRUCT *)nat;
            const uint32_t v[8] = { ci->CtlType, ci->CtlID, ci->hwndItem, ci->itemID1,
                                    ci->itemData1, ci->itemID2, ci->itemData2, 0x400 };
            memcpy(blob, v, len = sizeof(v));
            lend = 1;
        }
        break;
    case WM_MDICREATE:
        if (nat && nat == u->mdi_native)
            l = u->mdi_guest;
        break;
    case WM_SETTEXT: case WM_WININICHANGE: {
        const char *s = (const char *)nat;
        size_t n = s ? strlen(s) : 0;
        if (!s || (l = own_memory(c, s)) != 0)
            break;
        if (n < sizeof(blob)) {
            memcpy(blob, s, n);
            blob[n] = 0;
            len = (uint32_t)((n + 4) & ~3u);
        } else if ((big = pe_heap_alloc(c, c->heap, (uint32_t)n + 1u, 0)) != 0) {
            memcpy(win_pe_ptr(c->img, big, (uint32_t)n + 1u), s, n + 1);
            l = big;
        }
        break;
    }
    case WM_GETTEXT:
        if (!lp || !wp || (l = own_memory(c, nat)) != 0)
            break;
        if (wp <= sizeof(blob)) {
            len = (uint32_t)((wp + 3) & ~3u);
            memset(blob, 0, len);
        } else {
            l = big = pe_heap_alloc(c, c->heap, (uint32_t)wp, 1);
        }
        break;
    }
    if (len) {
        at = win_pe_blob(c, len);
        if (lend && u->lents < PE_LENT && at) {
            u->lent[u->lents].addr = at;
            u->lent[u->lents].native = nat;
            u->lent[u->lents++].msg = msg;
        } else {
            lend = 0;
        }
        if ((msg == WM_CREATE || msg == WM_NCCREATE) && lp)  /* the strings' place known now */
            create_to_guest(u, (const CREATESTRUCT *)nat, at, blob, sizeof(blob));
        l = at;
    }
    if (!len && msg >= 0xc000u && lp) {    /* a native DLL's structure (the Find dialog's) */
        uint32_t own = win_pe_dll_lparam(c, msg, (uint32_t)lp);
        if (own)
            l = own;
    }
    const uint32_t args[4] = { h, m, w, l };
    uint32_t r = win_pe_call(c, proc, args, 4, len ? blob : NULL, len, NULL);
    if (lend)
        u->lents--;
    if (big) {
        const char *s = msg == WM_GETTEXT ? (const char *)win_pe_ptr(c->img, big, (uint32_t)wp) : NULL;
        if (s) {
            uint32_t n = r < wp ? r : (uint32_t)wp - 1u;
            memcpy(nat, s, n);
            ((char *)nat)[n] = 0;
        }
        pe_heap_free(c, c->heap, big);
    }
    if (!len)
        return (LRESULT)r;
    switch (msg) {                          /* what it set in its copy */
    case WM_MEASUREITEM: {
        MEASUREITEMSTRUCT *mi = (MEASUREITEMSTRUCT *)nat;
        mi->itemWidth = pe_rd32(blob + 12);
        mi->itemHeight = pe_rd32(blob + 16);
        break;
    }
    case WM_GETMINMAXINFO: memcpy(nat, blob, sizeof(MINMAXINFO)); break;
    case WM_NCCALCSIZE: memcpy(nat, blob, sizeof(RECT)); break;
    case WM_WINDOWPOSCHANGING: windowpos((WINDOWPOS *)nat, blob, 0); break;
    case WM_GETTEXT: {
        uint32_t n = r < wp ? r : (uint32_t)wp - 1u;
        if (n >= len)
            n = len ? len - 1u : 0;
        memcpy(nat, blob, n);
        ((char *)nat)[n] = 0;
        break;
    }
    }
    return (LRESULT)r;
}

static int lent_of(pe_user *u, uint32_t addr, UINT msg)
{
    for (int i = u->lents - 1; i >= 0; i--)
        if (u->lent[i].addr == addr && u->lent[i].msg == msg)
            return i;
    return -1;
}

/* the controls' messages whose lParam is a string or a buffer (Win16's
 * numbers); a list's strings are no pointers when it draws them itself */
static int ctl_pointer(HWND h, int kind, UINT msg)
{
    switch (kind) {
    case CTL_EDIT:
        return msg == WM_USER + 2 || msg == WM_USER + 3 || msg == WM_USER + 4 ||
               msg == WM_USER + 0x12 || msg == WM_USER + 0x14 || msg == WM_USER + 0x1b;
    case CTL_LISTBOX: {
        int s = msg == WM_USER + 1 || msg == WM_USER + 2 || msg == WM_USER + 10 ||
                msg == WM_USER + 13 || msg == WM_USER + 16 || msg == WM_USER + 35;
        DWORD style = (DWORD)GetWindowLong(h, GWL_STYLE);
        if (s && (style & 0x30u) && !(style & 0x40u))   /* owner-drawn, no strings */
            return 0;
        return s || msg == WM_USER + 14 || msg == WM_USER + 18 || msg == WM_USER + 19 ||
               msg == WM_USER + 25;
    }
    case CTL_COMBOBOX: {
        int s = msg == WM_USER + 3 || msg == WM_USER + 8 || msg == WM_USER + 10 ||
                msg == WM_USER + 12 || msg == WM_USER + 13 || msg == WM_USER + 24;
        DWORD style = (DWORD)GetWindowLong(h, GWL_STYLE);
        if (s && (style & 0x30u) && !(style & 0x200u))
            return 0;
        return s || msg == WM_USER + 5 || msg == WM_USER + 18;
    }
    }
    return 0;
}

/* EM_GETHANDLE, EM_SETHANDLE: an edit control's text in a block of the
 * program's heap, copied there at each EM_GETHANDLE */
static __attribute__((noinline)) uint32_t edit_handle(pe_args *a, HWND h, int set, uint32_t mem)
{
    win_pe_ctx *c = a->ctx;
    static const char lo[] = "WINN.TextLo", hi[] = "WINN.TextHi";
    if (set) {
        const char *s = mem ? pe_str(a, mem) : NULL;
        if (s) {
            SetProp(h, lo, (HANDLE)LO(mem));
            SetProp(h, hi, (HANDLE)HI(mem));
            SendMessage(h, WM_SETTEXT, 0, (LPARAM)(uintptr_t)s);
        }
        return 0;
    }
    uint32_t n = (uint32_t)SendMessage(h, WM_GETTEXTLENGTH, 0, 0) + 1u;
    mem = LONG2(GetProp(h, lo), GetProp(h, hi));
    uint32_t size = mem ? pe_heap_size(c, c->heap, mem) : 0;
    if (size == 0xffffffffu || size < n) {
        if (size && size != 0xffffffffu)
            pe_heap_free(c, c->heap, mem);
        mem = pe_heap_alloc(c, c->heap, n + 256u, 1);
        SetProp(h, lo, (HANDLE)LO(mem));
        SetProp(h, hi, (HANDLE)HI(mem));
    }
    char *s = mem ? (char *)win_pe_ptr(c->img, mem, n) : NULL;
    if (s)
        SendMessage(h, WM_GETTEXT, n, (LPARAM)(uintptr_t)s);
    return mem;
}

/* The program's message for a native procedure (fn; NULL: SendMessage,
 * DefWindowProc ...: call) with its parameters converted: a copy lent
 * back to the native structure, a pointer of the program's to WINN's
 * where the message has one. */
typedef LRESULT (WINAPI *native_fn)(HWND, UINT, WPARAM, LPARAM);

/* WM_MDICREATE: Win32's MDICREATESTRUCT (36 bytes: class, title, owner, x,
 * y, cx, cy, style, lParam) as WINN's */
static __attribute__((noinline)) LRESULT mdi_create(pe_args *a, native_fn fn, WNDPROC proc,
                                                    HWND h, uint32_t lp)
{
    pe_user *u = a->ctx->user;
    const uint8_t *g = (const uint8_t *)pe_buf(a, lp, 36);
    if (!g || !u)
        return 0;
    char cls[64];
    MDICREATESTRUCT m;
    uint32_t c = pe_rd32(g), t = pe_rd32(g + 4);
    m.szClass = c >= 0x10000u ? pe_str(a, c) : GetAtomName((ATOM)c, cls, sizeof(cls)) ? cls : NULL;
    m.szTitle = t ? pe_str(a, t) : "";
    m.hOwner = pe_instance(a->ctx, pe_rd32(g + 8));
    m.x = (int)pe_rd32(g + 12);
    m.y = (int)pe_rd32(g + 16);
    m.cx = (int)pe_rd32(g + 20);
    m.cy = (int)pe_rd32(g + 24);
    m.style = (LONG)pe_rd32(g + 28);
    m.lParam = (LPARAM)pe_rd32(g + 32);
    if (!m.szClass || a->bad)
        return 0;
    const void *was = u->mdi_native;
    uint32_t was_guest = u->mdi_guest;
    u->mdi_native = &m;
    u->mdi_guest = lp;
    LRESULT r = proc ? CallWindowProc(proc, h, WM_MDICREATE, 0, (LPARAM)(uintptr_t)&m)
                     : fn(h, WM_MDICREATE, 0, (LPARAM)(uintptr_t)&m);
    u->mdi_native = was;
    u->mdi_guest = was_guest;
    return r;
}

/* DefFrameProc with its client window */
static HWND frame_client;
static LRESULT WINAPI def_frame(HWND h, UINT msg, WPARAM wp, LPARAM lp)
{
    return DefFrameProc(h, frame_client, msg, wp, lp);
}

static __attribute__((noinline)) LRESULT send_native(pe_args *a, native_fn fn, WNDPROC proc, HWND h, UINT msg,
                           uint32_t wp, uint32_t lp)
{
    pe_user *u = a->ctx->user;
    int kind = ctl_kind(h);
    UINT m = msg;
    uint32_t w = wp, l = lp;
    if (msg == WM_MDICREATE && kind == CTL_MDICLIENT && lp)
        return mdi_create(a, fn, proc, h, lp);
    if (msg == 0xf5 && kind == CTL_BUTTON) {        /* BM_CLICK */
        SendMessage(h, WM_LBUTTONDOWN, MK_LBUTTON, 0);
        return SendMessage(h, WM_LBUTTONUP, 0, 0);
    }
    if ((msg == 0xbc || msg == 0xbd) && kind == CTL_EDIT)   /* EM_SETHANDLE, EM_GETHANDLE */
        return (LRESULT)edit_handle(a, h, msg == 0xbc, wp);
    to_native(kind, &m, &w, &l);
    if (msg == WM_MDIACTIVATE && kind != CTL_MDICLIENT)
        w = lp == (uint32_t)h;                      /* a child's: whether it is it */
    int lent = u ? lent_of(u, lp, m) : -1;
    LPARAM nl = (LPARAM)l;
    if (lent >= 0) {
        nl = (LPARAM)(uintptr_t)u->lent[lent].native;
        if (m == WM_WINDOWPOSCHANGING || m == WM_WINDOWPOSCHANGED) {
            uint8_t *g = (uint8_t *)pe_buf(a, lp, 28);
            if (g)
                windowpos((WINDOWPOS *)u->lent[lent].native, g, 0);
        } else if (m == WM_NCCALCSIZE) {
            const uint8_t *g = (const uint8_t *)pe_buf(a, lp, sizeof(RECT));
            if (g)
                memcpy(u->lent[lent].native, g, sizeof(RECT));
        }
    } else if (l && (m == WM_SETTEXT || m == WM_GETTEXT || m == WM_WININICHANGE ||
                     m == WM_GETMINMAXINFO || (m == WM_NCCALCSIZE && !w) ||
                     ctl_pointer(h, kind, m))) {
        nl = (LPARAM)(uintptr_t)pe_buf(a, l, 1);
        if (!nl)
            return 0;
    }
    LRESULT r = proc ? CallWindowProc(proc, h, m, (WPARAM)w, nl) : fn(h, m, (WPARAM)w, nl);
    if (lent >= 0 && m == WM_WINDOWPOSCHANGING) {
        uint8_t *g = (uint8_t *)pe_buf(a, lp, 28);
        if (g)
            windowpos((WINDOWPOS *)u->lent[lent].native, g, 1);
    }
    if (lent >= 0 && m == WM_NCCALCSIZE) {
        uint8_t *g = (uint8_t *)pe_buf(a, lp, sizeof(RECT));
        if (g)
            memcpy(g, u->lent[lent].native, sizeof(RECT));
    }
    if (kind == CTL_MDICLIENT && msg == WM_MDIGETACTIVE) {
        uint8_t *g = lp ? (uint8_t *)pe_buf(a, lp, 4) : NULL;   /* BOOL *: maximized */
        if (g)
            pe_wr32(g, HI(r));
        return (LRESULT)LO(r);
    }
    /* EM_GETSEL's and CB_GETEDITSEL's: the start and the end where wParam
     * and lParam point */
    if ((kind == CTL_EDIT && msg == 0xb0) || (kind == CTL_COMBOBOX && msg == 0x140)) {
        uint8_t *s = wp ? (uint8_t *)pe_buf(a, wp, 4) : NULL;
        uint8_t *e = lp ? (uint8_t *)pe_buf(a, lp, 4) : NULL;
        if (s)
            pe_wr32(s, LO(r));
        if (e)
            pe_wr32(e, HI(r));
    }
    return r;
}

/* ---------------------------------------------------------------- window procedures */

static int own_class(pe_user *u, const char *name)
{
    for (int i = 0; i < PE_CLASSES; i++)
        if (u->cls[i].proc && !lstrcmpi(u->cls[i].name, name))
            return i;
    return -1;
}

static uint32_t window_proc(pe_user *u, HWND h)
{
    for (int i = 0; i < PE_SUBCLASSED; i++)
        if (u->sub[i].hwnd == h && u->sub[i].proc && !u->sub[i].old)
            return u->sub[i].proc;
    char name[64];
    GetClassName(h, name, sizeof(name));
    int c = own_class(u, name);
    return c >= 0 ? u->cls[c].proc : 0;
}

static LRESULT CALLBACK pe_wndproc(HWND h, UINT msg, WPARAM wp, LPARAM lp)
{
    pe_user *u = user_of(GetWindowTask(h));
    if (alive(u)) {
        uint32_t proc = window_proc(u, h);
        if (proc) {
            LRESULT r = message(u, proc, h, msg, wp, lp);
            if (msg == WM_NCDESTROY)
                for (int i = 0; i < PE_SUBCLASSED; i++)
                    if (u->sub[i].hwnd == h)
                        u->sub[i].hwnd = 0;
            return r;
        }
    }
    return DefWindowProc(h, msg, wp, lp);
}

/* a native window (a control) the program subclassed */
static LRESULT CALLBACK pe_subproc(HWND h, UINT msg, WPARAM wp, LPARAM lp)
{
    pe_user *u = user_of(GetWindowTask(h));
    for (pe_user *p = programs; !u && p; p = p->next)
        for (int i = 0; i < PE_SUBCLASSED; i++)
            if (p->sub[i].hwnd == h)
                u = p;
    for (int i = 0; u && i < PE_SUBCLASSED; i++)
        if (u->sub[i].hwnd == h && u->sub[i].old) {
            WNDPROC old = u->sub[i].old;
            if (!alive(u))
                return CallWindowProc(old, h, msg, wp, lp);
            LRESULT r = message(u, u->sub[i].proc, h, msg, wp, lp);
            if (msg == WM_NCDESTROY)
                u->sub[i].hwnd = 0;
            return r;
        }
    return DefWindowProc(h, msg, wp, lp);
}

static BOOL CALLBACK pe_dlgproc(HWND h, UINT msg, WPARAM wp, LPARAM lp)
{
    pe_user *u = user_of(GetWindowTask(h));
    if (!alive(u))
        return FALSE;
    int slot = -1;
    for (int i = 0; i < PE_DIALOGS; i++)
        if (u->dlg[i].hwnd == h)
            slot = i;
    for (int i = 0; slot < 0 && u->pending && i < PE_DIALOGS; i++)
        if (!u->dlg[i].hwnd) {
            slot = i;
            u->dlg[i].hwnd = h;
            u->dlg[i].proc = u->pending;
            u->dlg[i].param = u->pending_param;
            u->pending = 0;
        }
    if (slot < 0)
        return FALSE;
    if (msg == WM_INITDIALOG)
        lp = (LPARAM)u->dlg[slot].param;
    BOOL r = message(u, u->dlg[slot].proc, h, msg, wp, lp) != 0;
    if (msg == WM_NCDESTROY)
        u->dlg[slot].hwnd = 0;
    return r;
}

static void CALLBACK pe_timerproc(HWND h, UINT msg, UINT id, DWORD time)
{
    pe_user *u = user_of(h ? GetWindowTask(h) : GetCurrentTask());
    for (int i = 0; alive(u) && i < PE_TIMERS; i++)
        if (u->timer[i].proc && u->timer[i].hwnd == h && u->timer[i].id == id) {
            const uint32_t args[4] = { h, msg, id, time };
            win_pe_call(u->ctx, u->timer[i].proc, args, 4, NULL, 0, NULL);
            return;
        }
}

typedef struct { pe_user *u; uint32_t proc, lp; } enum_ctx;

static BOOL CALLBACK pe_enumproc(HWND h, LPARAM lp)
{
    const enum_ctx *e = (const enum_ctx *)(uintptr_t)lp;
    const uint32_t args[2] = { h, e->lp };
    return win_pe_call(e->u->ctx, e->proc, args, 2, NULL, 0, NULL) != 0;
}

/* ---------------------------------------------------------------- resources */

enum { RT_CURSOR_ = 1, RT_BITMAP_ = 2, RT_ICON_ = 3, RT_MENU_ = 4, RT_DIALOG_ = 5,
       RT_STRING_ = 6, RT_ACCELERATOR_ = 9, RT_GROUP_CURSOR_ = 12, RT_GROUP_ICON_ = 14 };

#define RT(n) ((const char *)(uintptr_t)(n))

/* a resource of the module of an instance: its bytes (the program's
 * memory) and size */
static const uint8_t *resource(pe_args *a, int m, int type, const char *name, uint32_t *n)
{
    uint32_t data = 0;
    if (m < 0 || !win_pe_resource(a->ctx->img, m, RT(type), name, &data, n))
        return NULL;
    return (const uint8_t *)win_pe_ptr(a->ctx->img, data, *n);
}

/* a Unicode string of a resource as a native one; *p past it */
static const char *ustr(const uint8_t **p, const uint8_t *end, char *out, size_t cap)
{
    size_t n = 0;
    while (*p + 2 <= end) {
        uint16_t c = pe_rd16(*p);
        *p += 2;
        if (!c) {
            out[n] = 0;
            return out;
        }
        if (n + 1 < cap)
            out[n++] = pe_narrow(c);
    }
    return NULL;
}

/* a name or a number (FFFFh, then it) of a template: a native LPCSTR */
static const char *sz_or_ord(const uint8_t **p, const uint8_t *end, char *out, size_t cap)
{
    if (*p + 2 > end)
        return NULL;
    if (pe_rd16(*p) == 0xffff) {
        if (*p + 4 > end)
            return NULL;
        uint16_t v = pe_rd16(*p + 2);
        *p += 4;
        return (const char *)(uintptr_t)v;
    }
    return ustr(p, end, out, cap);
}

static const uint8_t *menu_items(HMENU m, const uint8_t *p, const uint8_t *end, int ex)
{
    for (;;) {
        char text[128];
        UINT flags, id = 0, last;
        if (ex) {                           /* MENUEX: type, state, id, flags (word), text */
            p = (const uint8_t *)(((uintptr_t)p + 3) & ~(uintptr_t)3);
            if (p + 14 > end)
                return NULL;
            UINT type = pe_rd32(p), state = pe_rd32(p + 4);
            id = pe_rd32(p + 8);
            UINT res = pe_rd16(p + 12);
            p += 14;
            if (!ustr(&p, end, text, sizeof(text)))
                return NULL;
            last = res & 0x80u;
            flags = (type & 0x900u ? MF_SEPARATOR : 0) | (state & 0x0bu);
            if (res & 1u) {
                p = (const uint8_t *)(((uintptr_t)p + 3) & ~(uintptr_t)3);
                p += 4;                     /* its help id */
                HMENU sub = CreatePopupMenu();
                if (!(p = menu_items(sub, p, end, 1)))
                    return NULL;
                AppendMenu(m, flags | MF_POPUP, (UINT)sub, text);
            } else if ((type & 0x800u) || (!id && !text[0])) {
                AppendMenu(m, MF_SEPARATOR, 0, NULL);
            } else {
                AppendMenu(m, flags, id, text);
            }
        } else {
            if (p + 2 > end)
                return NULL;
            flags = pe_rd16(p);
            p += 2;
            if (!(flags & MF_POPUP)) {
                if (p + 2 > end)
                    return NULL;
                id = pe_rd16(p);
                p += 2;
            }
            if (!ustr(&p, end, text, sizeof(text)))
                return NULL;
            last = flags & 0x80u;
            UINT f = flags & ~0x80u;
            if (flags & MF_POPUP) {
                HMENU sub = CreatePopupMenu();
                if (!(p = menu_items(sub, p, end, 0)))
                    return NULL;
                AppendMenu(m, f, (UINT)sub, text);
            } else if (!f && !id && !text[0]) {
                AppendMenu(m, MF_SEPARATOR, 0, NULL);
            } else {
                AppendMenu(m, f, id, text);
            }
        }
        if (last)
            return p;
    }
}

static HMENU menu_from(const uint8_t *d, uint32_t n)
{
    if (!d || n < 4)
        return 0;
    int ex = pe_rd16(d) == 1;
    HMENU m = CreateMenu();
    if (!menu_items(m, d + 4 + (ex ? pe_rd16(d + 2) : 0), d + n, ex)) {
        DestroyMenu(m);
        return 0;
    }
    return m;
}

static HMENU load_menu(pe_args *a, int m, const char *name)
{
    uint32_t n = 0;
    const uint8_t *d = resource(a, m, RT_MENU_, name, &n);
    return menu_from(d, n);
}

static __attribute__((noinline)) HACCEL load_accelerators(pe_args *a, pe_user *u, int m, const char *name)
{
    uint32_t n;
    const uint8_t *d = resource(a, m, RT_ACCELERATOR_, name, &n);
    ACCEL_N acc[64];
    int k = 0;
    for (uint32_t i = 0; d && i + 8 <= n && k < 64; i += 8) {
        acc[k].fVirt = (BYTE)(d[i] & 0x1f);
        acc[k].key = pe_rd16(d + i + 2);
        acc[k++].cmd = pe_rd16(d + i + 4);
        if (d[i] & 0x80)
            break;
    }
    HACCEL h = k ? CreateAcceleratorTableN(acc, k) : 0;
    for (int i = 0; h && i < PE_ACCELS; i++)
        if (!u->accel[i]) {
            u->accel[i] = h;
            break;
        }
    return h;
}

/* an icon (kind 2), cursor (1) or bitmap (3) of a module, once each */
static __attribute__((noinline)) HANDLE load_image(pe_args *a, pe_user *u, int kind, int m, const char *name)
{
    uint32_t id = (uintptr_t)name < 0x10000u ? (uint32_t)(uintptr_t)name : 0;
    const char *nm = id ? "" : name;
    int free_slot = -1;
    for (int i = 0; i < PE_IMAGES; i++) {
        if (!u->image[i].h) {
            if (free_slot < 0)
                free_slot = i;
            continue;
        }
        if (kind != 3 && u->image[i].kind == kind && u->image[i].module == m &&
            u->image[i].id == id && !lstrcmpi(u->image[i].name, nm))
            return u->image[i].h;
    }
    uint32_t n;
    HANDLE h = 0;
    if (kind == 3) {
        const uint8_t *d = resource(a, m, RT_BITMAP_, name, &n);
        return d ? gdi_bitmap_from_dib(d, n) : 0;
    }
    const uint8_t *g = resource(a, m, kind == 1 ? RT_GROUP_CURSOR_ : RT_GROUP_ICON_, name, &n);
    uint16_t entry;
    if (g && win_group_pick(g, n, kind == 1, &entry)) {
        const uint8_t *d = resource(a, m, kind == 1 ? RT_CURSOR_ : RT_ICON_,
                                    (const char *)(uintptr_t)entry, &n);
        if (d && kind == 1 && n > 4)
            h = win_cursor_from_dib(d + 4, n - 4, pe_rd16(d), pe_rd16(d + 2));
        else if (d && kind == 2)
            h = win_icon_from_dib(d, n);
    }
    if (h && free_slot >= 0) {
        u->image[free_slot].h = h;
        u->image[free_slot].kind = (uint8_t)kind;
        u->image[free_slot].module = m;
        u->image[free_slot].id = id;
        lstrcpyn(u->image[free_slot].name, nm, sizeof(u->image[free_slot].name));
    }
    return h;
}

/* LoadString: string id is the (id % 16)th of block id / 16 + 1, each a
 * length (a word) and its Unicode characters */
static __attribute__((noinline)) uint32_t load_string(pe_args *a, int m, uint32_t id, uint32_t buf, int32_t max)
{
    uint32_t n;
    const uint8_t *d = resource(a, m, RT_STRING_, (const char *)(uintptr_t)(id / 16 + 1), &n);
    uint32_t at = 0;
    for (unsigned i = 0; d && i < id % 16u && at + 2 <= n; i++)
        at += 2u + 2u * pe_rd16(d + at);
    if (max <= 0)
        return 0;
    char *out = (char *)pe_buf(a, buf, (uint32_t)max);
    if (!out)
        return 0;
    uint32_t len = 0;
    if (d && at + 2 <= n) {
        len = pe_rd16(d + at);
        if (at + 2u + 2u * len > n)
            len = (n - at - 2u) / 2u;
        if (len > (uint32_t)max - 1u)
            len = (uint32_t)max - 1u;
        for (uint32_t i = 0; i < len; i++) {
            uint16_t c = pe_rd16(d + at + 2 + 2 * i);
            out[i] = pe_narrow(c);
        }
    }
    out[len] = 0;
    return len;
}

/* ---------------------------------------------------------------- dialogs */

/* A Win32 dialog template (DLGTEMPLATE or DLGTEMPLATEEX, Unicode) as
 * WINN's; the dialog made (modeless) or run, its procedure the program's
 * (proc, param WM_INITDIALOG's lParam) or a native one (COMMDLG's). */
static __attribute__((noinline)) int dialog(pe_args *a, pe_user *u, int m, const uint8_t *d,
                                            uint32_t n, HWND owner, uint32_t proc,
                                            uint32_t param, int modeless, DLGPROC native)
{
    static const char *const builtin[] = { "BUTTON", "EDIT", "STATIC", "LISTBOX",
                                           "SCROLLBAR", "COMBOBOX" };
    if (!d || n < 18)
        return -1;
    const uint8_t *p = d, *end = d + n;
    int ex = pe_rd16(d) == 1 && pe_rd16(d + 2) == 0xffff;
    DLGTEMPLATE_N t;
    memset(&t, 0, sizeof(t));
    unsigned count;
    if (ex) {
        if (n < 26)
            return -1;
        t.style = pe_rd32(p + 12);
        count = pe_rd16(p + 16);
        p += 18;
    } else {
        t.style = pe_rd32(p);
        count = pe_rd16(p + 8);
        p += 10;
    }
    t.x = (int16_t)pe_rd16(p);
    t.y = (int16_t)pe_rd16(p + 2);
    t.cx = (int16_t)pe_rd16(p + 4);
    t.cy = (int16_t)pe_rd16(p + 6);
    p += 8;
    /* the strings: an arena, so the template's pointers stay */
    char *arena = (char *)win_alloc(8192);
    DLGITEM_N *items = (DLGITEM_N *)win_alloc(sizeof(DLGITEM_N) * 64);
    int r = -1;
    HMENU hmenu = 0;
    size_t used = 0;
#define TAKE(sz) (used + (sz) <= 8192 ? arena + (used += (sz)) - (sz) : NULL)
    if (!arena || !items)
        goto done;
    char *buf = TAKE(64);
    const char *menu = sz_or_ord(&p, end, buf, 64);
    buf = TAKE(64);
    const char *cls = buf ? sz_or_ord(&p, end, buf, 64) : NULL;
    buf = TAKE(128);
    const char *caption = buf ? ustr(&p, end, buf, 128) : NULL;
    if (!buf || !caption || (!cls && p > end))
        goto done;
    t.klass = cls && ((uintptr_t)cls < 0x10000u || *cls) ? cls : NULL;
    t.caption = caption;
    if (menu && !(t.style & WS_CHILD) && ((uintptr_t)menu < 0x10000u || *menu))
        hmenu = load_menu(a, m, menu);
    if (t.style & DS_SETFONT) {
        if (p + 2 > end)
            goto done;
        t.pointsize = pe_rd16(p);
        p += ex ? 6 : 2;
        buf = TAKE(64);
        if (!buf || !(t.font = ustr(&p, end, buf, 64)))
            goto done;
    }
    unsigned k = 0;
    for (; k < count && k < 64; k++) {
        DLGITEM_N *it = &items[k];
        p = d + ((p - d + 3) & ~3);
        if (p + (ex ? 24 : 18) > end)
            goto done;
        if (ex) {
            it->style = pe_rd32(p + 8);
            p += 12;
        } else {
            it->style = pe_rd32(p);
            p += 8;
        }
        it->x = (int16_t)pe_rd16(p);
        it->y = (int16_t)pe_rd16(p + 2);
        it->cx = (int16_t)pe_rd16(p + 4);
        it->cy = (int16_t)pe_rd16(p + 6);
        it->id = (int16_t)pe_rd16(p + 8);
        p += ex ? 12 : 10;
        buf = TAKE(32);
        const char *kl = buf ? sz_or_ord(&p, end, buf, 32) : NULL;
        if (!kl && p > end)
            goto done;
        it->klass = (uintptr_t)kl < 0x10000u ? ((uintptr_t)kl >= 0x80 && (uintptr_t)kl < 0x86 ?
                                                 builtin[(uintptr_t)kl - 0x80] : "STATIC") : kl;
        buf = TAKE(128);
        const char *text = buf ? sz_or_ord(&p, end, buf, 128) : NULL;
        int icon = !lstrcmpi(it->klass, "STATIC") && (it->style & 0x0f) == SS_ICON;
        if ((uintptr_t)text < 0x10000u) {
            HICON ic = icon && text ? (HICON)load_image(a, u, 2, m, text) : 0;
            if (ic) {
                char *s = TAKE(8);
                if (s)
                    wsprintf(s, "\001%04X", (UINT)ic);
                it->text = s ? s : "";
            } else {
                it->text = "";
            }
        } else {
            it->text = text;
            if (icon && text[0]) {
                HICON ic = (HICON)load_image(a, u, 2, m, text);
                char *s = ic ? TAKE(8) : NULL;
                if (s) {
                    wsprintf(s, "\001%04X", (UINT)ic);
                    it->text = s;
                }
            }
        }
        if (p + 2 > end)
            goto done;
        p += 2 + pe_rd16(p);                /* its creation data */
    }
    t.cdit = (BYTE)k;
    if (native) {
        user_dialog_menu(hmenu);
        HINSTANCE inst = (HINSTANCE)u->task;
        r = modeless ? (int)CreateDialogIndirectN(inst, &t, items, owner, native)
                     : DialogBoxIndirectN(inst, &t, items, owner, native);
        hmenu = 0;
    } else {
        uint32_t outer = u->pending, outer_param = u->pending_param;
        u->pending = proc;
        u->pending_param = param;
        user_dialog_menu(hmenu);
        HINSTANCE inst = (HINSTANCE)u->task;
        r = modeless ? (int)CreateDialogIndirectN(inst, &t, items, owner, pe_dlgproc)
                     : DialogBoxIndirectN(inst, &t, items, owner, pe_dlgproc);
        u->pending = outer;
        u->pending_param = outer_param;
        hmenu = 0;
    }
done:
#undef TAKE
    if (hmenu)
        DestroyMenu(hmenu);
    win_free(items);
    win_free(arena);
    return r;
}

/* ---------------------------------------------------------------- wsprintf */

/* wvsprintf: the arguments dwords (a double two), %s a string of the
 * program's, %S (%ls) a Unicode one; the other way round in wvsprintfW
 * (wide; %hs an ANSI one in both) */
__attribute__((noinline)) uint32_t pe_format(pe_args *a, char *out, uint32_t cap, const char *fmt,
                                             uint32_t list, int wide_fn)
{
    win_pe_image *img = a->ctx->img;
    uint32_t n = 0;
    while (*fmt && n + 1 < cap) {
        if (*fmt != '%') {
            out[n++] = *fmt++;
            continue;
        }
        const char *start = fmt++;
        if (*fmt == '%') {
            out[n++] = '%';
            fmt++;
            continue;
        }
        char spec[24];
        size_t s = 0;
        spec[s++] = '%';
        while (*fmt == '-' || *fmt == '0' || *fmt == '#' || *fmt == ' ' || *fmt == '+')
            if (s < 8) spec[s++] = *fmt++; else fmt++;
        while (*fmt >= '0' && *fmt <= '9')
            if (s < 14) spec[s++] = *fmt++; else fmt++;
        if (*fmt == '.') {
            if (s < 15) spec[s++] = *fmt;
            fmt++;
            while (*fmt >= '0' && *fmt <= '9')
                if (s < 20) spec[s++] = *fmt++; else fmt++;
        }
        int wide = -1;
        while (*fmt == 'l' || *fmt == 'h' || *fmt == 'L' || *fmt == 'w') {
            wide = *fmt == 'l' || *fmt == 'w';
            fmt++;
        }
        char conv = *fmt ? *fmt++ : 0;
        const uint8_t *ap = (const uint8_t *)win_pe_ptr(img, list, 4);
        uint32_t v = ap ? pe_rd32(ap) : 0;
        char piece[300];
        piece[0] = 0;
        switch (conv) {
        case 'd': case 'i': case 'u': case 'x': case 'X': case 'c': case 'o':
            spec[s++] = conv == 'i' ? 'd' : conv;
            spec[s] = 0;
            if (conv == 'c')
                pe_fmt(piece, sizeof(piece), spec, (int)(wide > 0 || wide_fn ? pe_narrow((uint16_t)v)
                                                                               : (char)v));
            else if (conv == 'd')
                pe_fmt(piece, sizeof(piece), spec, (int)v);
            else
                pe_fmt(piece, sizeof(piece), spec, (unsigned)v);
            list += 4;
            break;
        case 's': case 'S': {
            char str[256];
            int uni = wide >= 0 ? wide : (conv == 'S') != wide_fn;
            size_t k = 0;
            if (!v) {
                pe_fmt(str, sizeof(str), "(null)");
            } else {
                for (; k + 1 < sizeof(str); k++) {
                    const uint8_t *c = (const uint8_t *)win_pe_ptr(img, v + (uni ? 2u : 1u) * k,
                                                                   uni ? 2u : 1u);
                    unsigned ch = c ? (uni ? pe_rd16(c) : *c) : 0;
                    if (!ch)
                        break;
                    str[k] = uni ? pe_narrow((uint16_t)ch) : (char)ch;
                }
                str[k] = 0;
            }
            spec[s++] = 's';
            spec[s] = 0;
            pe_fmt(piece, sizeof(piece), spec, str);
            list += 4;
            break;
        }
        default:                            /* as it is */
            pe_fmt(piece, sizeof(piece), "%.*s", (int)(fmt - start), start);
            break;
        }
        for (const char *q = piece; *q && n + 1 < cap; q++)
            out[n++] = *q;
    }
    out[n] = 0;
    return n;
}

/* ---------------------------------------------------------------- GDI's structures */

/* Win32's TEXTMETRICA: 11 LONGs, then its characters and bytes */
void pe_textmetric(const TEXTMETRIC *t, uint8_t *g)
{
    memset(g, 0, 56);
    const int v[11] = { t->tmHeight, t->tmAscent, t->tmDescent, t->tmInternalLeading,
                        t->tmExternalLeading, t->tmAveCharWidth, t->tmMaxCharWidth, t->tmWeight,
                        t->tmOverhang, t->tmDigitizedAspectX, t->tmDigitizedAspectY };
    for (int i = 0; i < 11; i++)
        pe_wr32(g + 4 * i, (uint32_t)v[i]);
    g[44] = t->tmFirstChar;
    g[45] = t->tmLastChar;
    g[46] = t->tmDefaultChar;
    g[47] = t->tmBreakChar;
    g[48] = t->tmItalic;
    g[49] = t->tmUnderlined;
    g[50] = t->tmStruckOut;
    g[51] = t->tmPitchAndFamily;
    g[52] = t->tmCharSet;
}

/* ---------------------------------------------------------------- DIB sections */

/* A DIB section is a bitmap of WINN's and the bits in the program's
 * memory it writes: they are given to the bitmap (SetDIBits) before it is
 * the source of a BitBlt, and before GDI draws into the DC it is in; what
 * the drawing changed comes back to the bits (the pixels it did not touch
 * keep the program's values, whatever its colour table) */
static struct pe_dib *dib_of_dc(pe_user *u, HDC dc)
{
    for (int i = 0; dc && i < PE_DIBS; i++)
        if (u->dib[i].h && u->dib[i].dc == dc)
            return &u->dib[i];
    return NULL;
}

static int dib_height(const struct pe_dib *d)
{
    int32_t h = (int32_t)pe_rd32(d->info + 8);
    return h < 0 ? -h : h;
}

static void dib_sync(pe_user *u, HDC dc)
{
    struct pe_dib *d = dib_of_dc(u, dc);
    if (!d)
        return;
    const BITMAPINFOHEADER *bih = (const BITMAPINFOHEADER *)d->info;
    uint32_t stride = (((uint32_t)bih->biWidth * bih->biBitCount + 31u) / 32u) * 4u;
    const void *bits = win_pe_ptr(u->ctx->img, d->bits, stride * (uint32_t)dib_height(d));
    if (bits)
        SetDIBits(dc, d->h, 0, (UINT)dib_height(d), bits, (const BITMAPINFO *)d->info,
                  DIB_RGB_COLORS);
}

/* a drawing into a DC (its first argument): the DIB section in it, its
 * pixels before (NULL: none there) */
typedef struct { struct pe_dib *d; uint8_t *before; } dib_draw;

void *win_pe_dib_begin(win_pe_ctx *ctx, HDC dc)
{
    pe_user *u = ctx ? user_of(ctx->task) : NULL;
    struct pe_dib *d = u ? dib_of_dc(u, dc) : NULL;
    if (!d)
        return NULL;
    dib_sync(u, dc);
    dib_draw *t = (dib_draw *)win_alloc(sizeof(dib_draw));
    if (t && (t->before = gdi_bitmap_snapshot(d->h)) == NULL) {
        win_free(t);
        t = NULL;
    }
    if (t)
        t->d = d;
    return t;
}

void win_pe_dib_end(win_pe_ctx *ctx, void *token)
{
    dib_draw *t = (dib_draw *)token;
    if (!t)
        return;
    struct pe_dib *d = t->d;
    const BITMAPINFOHEADER *bih = (const BITMAPINFOHEADER *)d->info;
    uint32_t stride = (((uint32_t)bih->biWidth * bih->biBitCount + 31u) / 32u) * 4u;
    void *bits = d->h ? win_pe_ptr(ctx->img, d->bits, stride * (uint32_t)dib_height(d)) : NULL;
    if (bits)
        gdi_bitmap_changes(d->h, t->before, bits, (const BITMAPINFO *)d->info);
    win_free(t->before);
    win_free(t);
}

/* the bitmap: its bits zeroed in the program's heap, their address at
 * *bits (the program's) */
static __attribute__((noinline)) uint32_t dib_create(pe_args *a, pe_user *u, HDC dc,
                                                     uint32_t info, int pal, uint8_t *bits)
{
    const uint8_t *bi = (const uint8_t *)pe_buf(a, info, 40);
    int i = 0;
    while (i < PE_DIBS && u->dib[i].h)
        i++;
    if (!bi || i == PE_DIBS || pe_rd32(bi) < 40)
        return 0;
    int32_t w = (int32_t)pe_rd32(bi + 4), h = (int32_t)pe_rd32(bi + 8);
    unsigned bpp = pe_rd16(bi + 14), used = pe_rd32(bi + 32);
    if (w <= 0 || !h || w > 4096 || h > 4096 || h < -4096 ||
        (bpp != 1 && bpp != 4 && bpp != 8 && bpp != 16 && bpp != 24 && bpp != 32) ||
        pe_rd32(bi + 16) != 0)              /* BI_RGB only */
        return 0;
    unsigned colors = bpp <= 8 ? (used && used < (1u << bpp) ? used : 1u << bpp) : 0;
    const uint8_t *table = colors ? (const uint8_t *)pe_buf(a, info + pe_rd32(bi), 4u * colors) : NULL;
    if (colors && !table)
        return 0;
    struct pe_dib *d = &u->dib[i];
    memset(d->info, 0, sizeof(d->info));
    memcpy(d->info, bi, 40);
    pe_wr32(d->info, 40);
    pe_wr32(d->info + 32, colors);
    if (table) {
        if (pal)                            /* DIB_PAL_COLORS: indexes, as gray */
            for (unsigned k = 0; k < colors; k++)
                d->info[40 + 4 * k] = d->info[41 + 4 * k] = d->info[42 + 4 * k] =
                    (uint8_t)(k * 255u / (colors > 1 ? colors - 1 : 1));
        else
            memcpy(d->info + 40, table, 4u * colors);
    }
    uint32_t stride = (((uint32_t)w * bpp + 31u) / 32u) * 4u;
    uint32_t size = stride * (uint32_t)(h < 0 ? -h : h);
    d->bits = pe_heap_alloc(u->ctx, u->ctx->heap, size, 1);
    if (!d->bits)
        return 0;
    BITMAPINFOHEADER bih;
    memcpy(&bih, d->info, sizeof(bih));
    d->h = CreateDIBitmap(dc ? dc : 0, &bih, 0, NULL, NULL, DIB_RGB_COLORS);
    if (!d->h) {
        pe_heap_free(u->ctx, u->ctx->heap, d->bits);
        return 0;
    }
    d->dc = 0;
    if (bits)
        pe_wr32(bits, d->bits);
    return d->h;
}

/* SetDIBColorTable, GetDIBColorTable of the DIB section in a DC */
static uint32_t dib_colors(pe_args *a, pe_user *u, HDC dc, uint32_t start, uint32_t n,
                           uint32_t colors, int set)
{
    struct pe_dib *d = dib_of_dc(u, dc);
    uint32_t have = d ? pe_rd32(d->info + 32) : 0;
    if (!d || start >= have)
        return 0;
    if (n > have - start)
        n = have - start;
    uint8_t *p = (uint8_t *)pe_buf(a, colors, 4u * n);
    if (!p)
        return 0;
    if (set)
        memcpy(d->info + 40 + 4 * start, p, 4u * n);
    else
        memcpy(p, d->info + 40 + 4 * start, 4u * n);
    return n;
}

/* ---------------------------------------------------------------- WinG */

/* WING32.DLL (Win32s' games): its DCs are memory DCs, its bitmaps DIB
 * sections (top-down, 8 bits, as it recommends) */
static const struct { const char *name; int args; } wing_fns[] = {
    { "WinGCreateDC", 0 }, { "WinGRecommendDIBFormat", 4 }, { "WinGCreateBitmap", 12 },
    { "WinGGetDIBPointer", 8 }, { "WinGGetDIBColorTable", 16 }, { "WinGSetDIBColorTable", 16 },
    { "WinGBitBlt", 32 }, { "WinGStretchBlt", 40 }, { "WinGCreateHalftonePalette", 0 },
    { "WinGCreateHalftoneBrush", 12 },
};
#define WING_FNS (sizeof(wing_fns) / sizeof(wing_fns[0]))

uint32_t win_pe_wing_proc(win_pe_image *img, const char *name)
{
    for (unsigned i = 0; i < WING_FNS; i++)
        if (!strcmp(wing_fns[i].name, name))
            return win_pe_thunk(img, (uint16_t)(WIN_PE_SERVICE_WING + i), wing_fns[i].args);
    return 0;
}

static __attribute__((noinline)) int wing(pe_args *a, pe_user *u, unsigned i, uint32_t *eax)
{
    uint32_t v = 0;
    switch (i) {
    case 0: v = CreateCompatibleDC(0); break;
    case 1: {                               /* 8 bits, top-down */
        uint8_t *bi = (uint8_t *)pe_buf(a, pe_arg(a, 0), 40);
        if (bi) {
            memset(bi, 0, 40);
            pe_wr32(bi, 40);
            pe_wr32(bi + 4, 1);
            pe_wr32(bi + 8, 0xffffffffu);
            pe_wr16(bi + 12, 1);
            pe_wr16(bi + 14, 8);
            v = 1;
        }
        break;
    }
    case 2: {
        uint8_t *bp = pe_arg(a, 2) ? (uint8_t *)pe_buf(a, pe_arg(a, 2), 4) : NULL;
        v = dib_create(a, u, (HDC)pe_arg(a, 0), pe_arg(a, 1), 0, bp);
        break;
    }
    case 3:                                 /* WinGGetDIBPointer */
        for (int k = 0; k < PE_DIBS; k++)
            if (u->dib[k].h && u->dib[k].h == (HBITMAP)pe_arg(a, 0)) {
                uint8_t *bi = pe_arg(a, 1) ? (uint8_t *)pe_buf(a, pe_arg(a, 1), 40) : NULL;
                if (bi)
                    memcpy(bi, u->dib[k].info, 40);
                v = u->dib[k].bits;
            }
        break;
    case 4: case 5:
        v = dib_colors(a, u, (HDC)pe_arg(a, 0), pe_arg(a, 1), pe_arg(a, 2), pe_arg(a, 3), i == 5);
        break;
    case 6:
        dib_sync(u, (HDC)pe_arg(a, 5));
        v = BitBlt((HDC)pe_arg(a, 0), (int)pe_arg(a, 1), (int)pe_arg(a, 2), (int)pe_arg(a, 3),
                   (int)pe_arg(a, 4), (HDC)pe_arg(a, 5), (int)pe_arg(a, 6), (int)pe_arg(a, 7),
                   SRCCOPY);
        break;
    case 7:
        dib_sync(u, (HDC)pe_arg(a, 5));
        v = StretchBlt((HDC)pe_arg(a, 0), (int)pe_arg(a, 1), (int)pe_arg(a, 2), (int)pe_arg(a, 3),
                       (int)pe_arg(a, 4), (HDC)pe_arg(a, 5), (int)pe_arg(a, 6), (int)pe_arg(a, 7),
                       (int)pe_arg(a, 8), (int)pe_arg(a, 9), SRCCOPY);
        break;
    case 8: v = GetStockObject(DEFAULT_PALETTE); break;
    case 9: v = CreateSolidBrush(pe_arg(a, 1)); break;
    default: return 0;
    }
    *eax = v;
    return 1;
}

/* ---------------------------------------------------------------- the services */

/* a message from the program's MSG (28 bytes) */
static int msg_in(pe_args *a, uint32_t p, MSG *m)
{
    const uint8_t *g = (const uint8_t *)pe_buf(a, p, 28);
    if (!g)
        return 0;
    m->hwnd = (HWND)pe_rd32(g);
    m->message = pe_rd32(g + 4);
    uint32_t w = pe_rd32(g + 8), l = pe_rd32(g + 12);
    UINT msg = m->message;
    to_native(ctl_kind(m->hwnd), &msg, &w, &l);
    m->message = msg;
    m->wParam = w;
    m->lParam = (LPARAM)l;
    m->time = pe_rd32(g + 16);
    m->pt.x = (int)pe_rd32(g + 20);
    m->pt.y = (int)pe_rd32(g + 24);
    return 1;
}

static void msg_out(pe_args *a, uint32_t p, const MSG *m)
{
    uint8_t *g = (uint8_t *)pe_buf(a, p, 28);
    if (!g)
        return;
    UINT msg = m->message;
    uint32_t w = (uint32_t)m->wParam, l = (uint32_t)m->lParam;
    to_guest(ctl_kind(m->hwnd), &msg, &w, &l);
    pe_wr32(g, m->hwnd);
    pe_wr32(g + 4, msg);
    pe_wr32(g + 8, w);
    pe_wr32(g + 12, l);
    pe_wr32(g + 16, m->time);
    pe_wr32(g + 20, (uint32_t)m->pt.x);
    pe_wr32(g + 24, (uint32_t)m->pt.y);
}

/* WNDCLASSA at p (40 bytes; WNDCLASSEXA's past its size): the class
 * registered with pe_wndproc, its procedure and menu kept */
static __attribute__((noinline)) uint32_t register_class(pe_args *a, pe_user *u, uint32_t p)
{
    const uint8_t *g = (const uint8_t *)pe_buf(a, p, 40);
    if (!g)
        return 0;
    int i = 0;
    while (i < PE_CLASSES && u->cls[i].proc)
        i++;
    uint32_t name = pe_rd32(g + 36);
    if (i == PE_CLASSES)
        return 0;
    if (name < 0x10000u) {
        if (!GetAtomName((ATOM)name, u->cls[i].name, sizeof(u->cls[i].name)))
            return 0;
    } else {
        const char *s = pe_str(a, name);
        if (!s)
            return 0;
        lstrcpyn(u->cls[i].name, s, sizeof(u->cls[i].name));
    }
    WNDCLASS wc;
    memset(&wc, 0, sizeof(wc));
    wc.style = pe_rd32(g);
    wc.lpfnWndProc = pe_wndproc;
    wc.cbClsExtra = (int)pe_rd32(g + 8);
    wc.cbWndExtra = (int)pe_rd32(g + 12);
    wc.hInstance = pe_instance(u->ctx, pe_rd32(g + 16));
    wc.hIcon = (HICON)pe_rd32(g + 20);
    wc.hCursor = (HCURSOR)pe_rd32(g + 24);
    wc.hbrBackground = (HBRUSH)pe_rd32(g + 28);
    wc.lpszClassName = u->cls[i].name;
    ATOM v = RegisterClass(&wc);
    if (!v)
        return 0;
    u->cls[i].proc = pe_rd32(g + 4);
    u->cls[i].module = pe_module_of_instance(u->ctx, pe_rd32(g + 16));
    uint32_t menu = pe_rd32(g + 32);
    u->cls[i].menu = menu < 0x10000u ? menu : 0;
    u->cls[i].menu_name[0] = 0;
    if (menu >= 0x10000u) {
        const char *s = pe_str(a, menu);
        if (s)
            lstrcpyn(u->cls[i].menu_name, s, sizeof(u->cls[i].menu_name));
    }
    return v;
}

static __attribute__((noinline)) uint32_t create_window(pe_args *a, pe_user *u)
{
    uint32_t exstyle = pe_arg(a, 0), cls = pe_arg(a, 1), title = pe_arg(a, 2);
    uint32_t style = pe_arg(a, 3);
    int x = (int)pe_arg(a, 4), y = (int)pe_arg(a, 5), cx = (int)pe_arg(a, 6), cy = (int)pe_arg(a, 7);
    HWND parent = (HWND)pe_arg(a, 8);
    HMENU menu = (HMENU)pe_arg(a, 9);
    uint32_t inst = pe_arg(a, 10), param = pe_arg(a, 11);
    char cname[64];
    const char *c = cls < 0x10000u ? (GetAtomName((ATOM)cls, cname, sizeof(cname)) ? cname : NULL)
                                   : pe_str(a, cls);
    const char *t = title ? pe_str(a, title) : "";
    if (a->bad || !c)
        return 0;
    int k = (style & WS_CHILD) ? -1 : own_class(u, c);
    if (!menu && k >= 0) {
        if (u->cls[k].menu)
            menu = load_menu(a, u->cls[k].module, (const char *)(uintptr_t)u->cls[k].menu);
        else if (u->cls[k].menu_name[0])
            menu = load_menu(a, u->cls[k].module, u->cls[k].menu_name);
    }
    void *params = (void *)(uintptr_t)param;
    CLIENTCREATESTRUCT cc;
    if (!lstrcmpi(c, "MDICLIENT")) {        /* its own: the Window menu, the first child's id */
        const uint8_t *g = param ? (const uint8_t *)pe_buf(a, param, 8) : NULL;
        cc.hWindowMenu = g ? (HMENU)pe_rd32(g) : 0;
        cc.idFirstChild = g ? pe_rd32(g + 4) & 0xffffu : 0;
        params = g ? &cc : NULL;
    }
    return CreateWindowEx(exstyle, c, t ? t : "", style, x, y, cx, cy, parent, menu,
                          pe_instance(u->ctx, inst ? inst : 1u), params);
}

/* SetWindowLong(GWL_WNDPROC): the program's procedure for a window of
 * its own classes, or a native one subclassed; the one before as the
 * program holds it */
static uint32_t subclass(pe_user *u, HWND h, uint32_t proc)
{
    WNDPROC native = token_native(u, proc);
    WNDPROC cur = (WNDPROC)(intptr_t)GetWindowLong(h, GWL_WNDPROC);
    uint32_t old;
    int slot = -1, free_slot = -1;
    for (int i = 0; i < PE_SUBCLASSED; i++) {
        if (u->sub[i].hwnd == h)
            slot = i;
        else if (!u->sub[i].hwnd && free_slot < 0)
            free_slot = i;
    }
    if (cur == pe_wndproc)
        old = window_proc(u, h);
    else if (cur == pe_subproc && slot >= 0)
        old = u->sub[slot].proc;
    else
        old = native_token(u, cur);
    if (native) {                           /* a native one back */
        if (slot >= 0)
            u->sub[slot].hwnd = 0;
        SetWindowLong(h, GWL_WNDPROC, (LONG)(intptr_t)native);
        return old;
    }
    if (slot < 0)
        slot = free_slot;
    if (slot < 0)
        return 0;
    u->sub[slot].hwnd = h;
    u->sub[slot].proc = proc;
    if (cur == pe_wndproc) {
        u->sub[slot].old = NULL;            /* its class's, replaced */
    } else {
        if (cur != pe_subproc)
            u->sub[slot].old = cur;
        SetWindowLong(h, GWL_WNDPROC, (LONG)(intptr_t)pe_subproc);
    }
    return old;
}

static uint32_t userdata(pe_user *u, HWND h, int set, uint32_t v)
{
    int free_slot = -1;
    for (int i = 0; i < PE_USERDATA; i++) {
        if (u->userdata[i].hwnd == h && IsWindow(h)) {
            uint32_t old = u->userdata[i].value;
            if (set)
                u->userdata[i].value = v;
            return old;
        }
        if ((!u->userdata[i].hwnd || !IsWindow(u->userdata[i].hwnd)) && free_slot < 0)
            free_slot = i;
    }
    if (set && free_slot >= 0) {
        u->userdata[free_slot].hwnd = h;
        u->userdata[free_slot].value = v;
    }
    return 0;
}

static uint32_t window_long(pe_args *a, pe_user *u, int set)
{
    HWND h = (HWND)pe_arg(a, 0);
    int index = (int)pe_arg(a, 1);
    uint32_t v = pe_arg(a, 2);
    switch (index) {
    case -4:                                /* GWL_WNDPROC */
        if (set)
            return subclass(u, h, v);
        {
            WNDPROC cur = (WNDPROC)(intptr_t)GetWindowLong(h, GWL_WNDPROC);
            if (cur == pe_wndproc)
                return window_proc(u, h);
            for (int i = 0; cur == pe_subproc && i < PE_SUBCLASSED; i++)
                if (u->sub[i].hwnd == h)
                    return u->sub[i].proc;
            return native_token(u, cur);
        }
    case -6: {                              /* GWL_HINSTANCE */
        uint32_t i = GetWindowWord(h, -6);
        return i == (uint32_t)u->task ? u->ctx->img->mod[0].base : i;
    }
    case -8: case -12:                      /* GWL_HWNDPARENT, GWL_ID */
        return set ? SetWindowWord(h, index, (WORD)v) : GetWindowWord(h, index);
    case -21:                               /* GWL_USERDATA */
        return userdata(u, h, set, v);
    case 4:                                 /* DWL_DLGPROC of its dialogs */
        for (int i = 0; i < PE_DIALOGS; i++)
            if (u->dlg[i].hwnd == h) {
                uint32_t old = u->dlg[i].proc;
                if (set)
                    u->dlg[i].proc = v;
                return old;
            }
        break;
    }
    return set ? (uint32_t)SetWindowLong(h, index, (LONG)v) : (uint32_t)GetWindowLong(h, index);
}

/* GetClassInfo(Ex): WNDCLASSA at buf (WNDCLASSEXA's past its size) */
static uint32_t class_info(pe_args *a, pe_user *u, uint32_t inst, uint32_t name, uint8_t *g)
{
    char cname[64];
    const char *c = name < 0x10000u ? (GetAtomName((ATOM)name, cname, sizeof(cname)) ? cname : NULL)
                                    : pe_str(a, name);
    WNDCLASS wc;
    if (!c || !g || !GetClassInfo(pe_instance(u->ctx, inst), c, &wc))
        return 0;
    int k = own_class(u, c);
    pe_wr32(g, wc.style);
    pe_wr32(g + 4, k >= 0 ? u->cls[k].proc : native_token(u, wc.lpfnWndProc));
    pe_wr32(g + 8, (uint32_t)wc.cbClsExtra);
    pe_wr32(g + 12, (uint32_t)wc.cbWndExtra);
    pe_wr32(g + 16, k >= 0 ? inst : 0);
    pe_wr32(g + 20, wc.hIcon);
    pe_wr32(g + 24, wc.hCursor);
    pe_wr32(g + 28, wc.hbrBackground);
    pe_wr32(g + 32, k >= 0 ? u->cls[k].menu : 0);
    pe_wr32(g + 36, name);
    return 1;
}

/* the module an instance's resources are of; -1 the system's (0) */
static int res_module(pe_args *a, uint32_t inst)
{
    return inst ? pe_module_of_instance(a->ctx, inst) : -1;
}

/* COMMDLG's dialog of a template of the program's (core/pe_dlls.c): inst's
 * resource tpl (a name's address or a number), or the template at tpl
 * (handle: a block of its memory) */
int win_pe_dialog_native(pe_args *a, uint32_t inst, uint32_t tpl, int handle, HWND owner,
                         DLGPROC proc, int modeless)
{
    pe_user *u = user_of(a->ctx->task);
    if (!alive(u) || !proc)
        return -1;
    const uint8_t *d;
    uint32_t size = 0;
    int m;
    if (handle) {
        d = (const uint8_t *)pe_buf(a, tpl, 18);
        win_pe_mem *mem = d ? win_pe_mem_of(a->ctx->img, tpl) : NULL;
        size = mem ? mem->base + mem->size - tpl : 0;
        if (size > 0x10000u)
            size = 0x10000u;
        m = res_module(a, inst);
    } else {
        const char *name = tpl < 0x10000u ? (const char *)(uintptr_t)tpl : pe_str(a, tpl);
        m = res_module(a, inst);
        d = a->bad || !name ? NULL : resource(a, m, RT_DIALOG_, name, &size);
    }
    return dialog(a, u, m, d, d ? size : 0, owner, 0, 0, modeless, proc);
}

/* a window procedure of the program's (a dialog's hook) called with a
 * message as USER sends it */
uint32_t win_pe_message(win_pe_ctx *ctx, uint32_t proc, HWND h, UINT msg, WPARAM wp, LPARAM lp)
{
    pe_user *u = ctx ? user_of(ctx->task) : NULL;
    return alive(u) && proc ? (uint32_t)message(u, proc, h, msg, wp, lp) : 0;
}

/* ---------------------------------------------------------------- Win32s' more */

#define PE_HOOKS 16
#define HOOK_TYPES 12                   /* WH_MSGFILTER (-1) to WH_SHELL (10) */

/* the programs' hooks: their type, procedure, number (the HHOOK's low
 * word; the next in a chain the one made before) */
static struct { pe_user *u; int type; uint32_t proc; uint16_t id; } hooks[PE_HOOKS];
static uint16_t hook_ids;

static LRESULT pe_hook(int type, int code, WPARAM wp, LPARAM lp);

static void hooks_update(void)
{
    unsigned types = 0;
    for (int i = 0; i < PE_HOOKS; i++)
        if (hooks[i].u && hooks[i].type != WH_JOURNALRECORD && hooks[i].type != WH_JOURNALPLAYBACK)
            types |= USER_HOOK_BIT(hooks[i].type);
    user_set_hooks_of(1, types, types ? pe_hook : NULL);
}

/* the program's hook of the type made before the one numbered id (0: its
 * last one); -1 none */
static int hook_next(pe_user *u, int type, uint16_t id)
{
    int best = -1;
    for (int i = 0; i < PE_HOOKS; i++)
        if (hooks[i].u == u && hooks[i].type == type && (!id || hooks[i].id < id) &&
            (best < 0 || hooks[i].id > hooks[best].id))
            best = i;
    return best;
}

static uint32_t hook_add(pe_user *u, int type, uint32_t proc)
{
    if (type < -1 || type > WH_SHELL || !proc)
        return 0;
    for (int i = 0; i < PE_HOOKS; i++)
        if (!hooks[i].u) {
            if (!++hook_ids)
                hook_ids = 1;
            hooks[i].u = u;
            hooks[i].type = type;
            hooks[i].proc = proc;
            hooks[i].id = hook_ids;
            hooks_update();
            return 0x484b0000u | hook_ids;
        }
    return 0;
}

static void hooks_end(pe_user *u)
{
    for (int i = 0; i < PE_HOOKS; i++)
        if (hooks[i].u == u)
            hooks[i].u = NULL;
    hooks_update();
}

/* a MSG in the program's layout (28 bytes), and back */
static void msg_pack(const MSG *m, uint8_t *g)
{
    UINT msg = m->message;
    uint32_t w = (uint32_t)m->wParam, l = (uint32_t)m->lParam;
    to_guest(ctl_kind(m->hwnd), &msg, &w, &l);
    pe_wr32(g, m->hwnd);
    pe_wr32(g + 4, msg);
    pe_wr32(g + 8, w);
    pe_wr32(g + 12, l);
    pe_wr32(g + 16, m->time);
    pe_wr32(g + 20, (uint32_t)m->pt.x);
    pe_wr32(g + 24, (uint32_t)m->pt.y);
}

static void msg_unpack(const uint8_t *g, MSG *m)
{
    m->hwnd = (HWND)pe_rd32(g);
    UINT msg = pe_rd32(g + 4);
    uint32_t w = pe_rd32(g + 8), l = pe_rd32(g + 12);
    to_native(ctl_kind(m->hwnd), &msg, &w, &l);
    m->message = msg;
    m->wParam = w;
    m->lParam = (LPARAM)l;
}

/* USER's call: the program's last hook of the type, with a copy of what
 * lParam points to in Win32's layout (CBT_CREATEWND and its CREATESTRUCT,
 * CBTACTIVATESTRUCT, CWPSTRUCT, MSG, MOUSEHOOKSTRUCT); a MSG it changed
 * back. The program: a message sent, the window's; else the current task. */
static __attribute__((noinline)) LRESULT pe_hook(int type, int code, WPARAM wp, LPARAM lp)
{
    int msg = type == WH_GETMESSAGE || type == WH_MSGFILTER || type == WH_SYSMSGFILTER;
    const CWPSTRUCT *cwp = (const CWPSTRUCT *)(uintptr_t)lp;
    if ((type == WH_CALLWNDPROC || msg || type == WH_MOUSE) && !lp)
        return 0;
    pe_user *u = user_of(type == WH_CALLWNDPROC ? GetWindowTask(cwp->hwnd) : GetCurrentTask());
    int i = alive(u) ? hook_next(u, type, 0) : -1;
    if (i < 0)
        return 0;
    win_pe_ctx *c = u->ctx;
    uint8_t blob[264];
    uint32_t len = 0, at;
    if (msg) {
        msg_pack((const MSG *)(uintptr_t)lp, blob);
        len = 28;
    } else if (type == WH_MOUSE) {
        const MOUSEHOOKSTRUCT *mh = (const MOUSEHOOKSTRUCT *)(uintptr_t)lp;
        pe_wr32(blob, (uint32_t)mh->pt.x);
        pe_wr32(blob + 4, (uint32_t)mh->pt.y);
        pe_wr32(blob + 8, mh->hwnd);
        pe_wr32(blob + 12, mh->wHitTestCode);
        pe_wr32(blob + 16, mh->dwExtraInfo);
        len = 20;
    } else if (type == WH_CALLWNDPROC) {
        UINT m = cwp->message;
        uint32_t w = (uint32_t)cwp->wParam, l = (uint32_t)cwp->lParam;
        to_guest(ctl_kind(cwp->hwnd), &m, &w, &l);
        pe_wr32(blob, l);
        pe_wr32(blob + 4, w);
        pe_wr32(blob + 8, m);
        pe_wr32(blob + 12, cwp->hwnd);
        len = 16;
    } else if (type == WH_CBT && code == HCBT_ACTIVATE && lp) {
        const CBTACTIVATESTRUCT *ca = (const CBTACTIVATESTRUCT *)(uintptr_t)lp;
        pe_wr32(blob, (uint32_t)ca->fMouse);
        pe_wr32(blob + 4, ca->hWndActive);
        len = 8;
    } else if (type == WH_CBT && code == HCBT_CREATEWND && lp) {
        const CBT_CREATEWND *cw = (const CBT_CREATEWND *)(uintptr_t)lp;
        len = cw->lpcs ? 8u + create_to_guest(u, cw->lpcs, 0, blob + 8, sizeof(blob) - 8) : 8u;
        at = win_pe_blob(c, len);
        if (!at)
            return 0;
        if (cw->lpcs)
            create_to_guest(u, cw->lpcs, at + 8, blob + 8, sizeof(blob) - 8);
        pe_wr32(blob, cw->lpcs ? at + 8 : 0);
        pe_wr32(blob + 4, cw->hwndInsertAfter);
    }
    at = len ? win_pe_blob(c, len) : 0;
    if (len && !at)
        return 0;
    const uint32_t args[3] = { (uint32_t)code, (uint32_t)wp, len ? at : (uint32_t)lp };
    LRESULT r = (LRESULT)win_pe_call(c, hooks[i].proc, args, 3, len ? blob : NULL, len, NULL);
    if (msg)
        msg_unpack(blob, (MSG *)(uintptr_t)lp);
    return r;
}

/* the program's HGLOBALs on the clipboard: native blocks; what it gets, a
 * block of its heap (the clipboard's: freed with the next of its format) */
static int clip_gdi(UINT fmt)
{
    return fmt == CF_BITMAP || fmt == CF_PALETTE || fmt == CF_DSPBITMAP || fmt == 14 ||
           fmt == 0x8e;
}

static uint32_t clip_set(pe_args *a, UINT fmt, uint32_t h)
{
    win_pe_ctx *c = a->ctx;
    if (!h || clip_gdi(fmt))
        return SetClipboardData(fmt, (HANDLE)h) || !h ? h : 0;
    uint32_t n = pe_heap_size(c, c->heap, h);
    const uint8_t *s = n ? (const uint8_t *)pe_buf(a, h, n) : NULL;
    if (!s)
        return 0;
    HGLOBAL g;
    if (fmt == CF_METAFILEPICT || fmt == CF_DSPMETAFILEPICT) {
        if (n < 16 || pe_rd32(s + 12) > UINT16_MAX)
            return 0;
        METAFILEPICT picture = { (int32_t)pe_rd32(s), (int32_t)pe_rd32(s + 4),
                                 (int32_t)pe_rd32(s + 8), (HMETAFILE)pe_rd32(s + 12) };
        g = clip_pack_metafile(&picture);
        if (!g)
            return 0;
    } else {
        g = GlobalAlloc(GMEM_MOVEABLE | GMEM_DDESHARE, n);
        void *p = g ? GlobalLock(g) : NULL;
        if (!p) {
            if (g)
                GlobalFree(g);
            return 0;
        }
        memcpy(p, s, n);
        GlobalUnlock(g);
    }
    if (!SetClipboardData(fmt, g)) {
        GlobalFree(g);
        return 0;
    }
    pe_heap_free(c, c->heap, h);            /* the clipboard's now */
    return h;
}

static uint32_t clip_get(pe_user *u, UINT fmt)
{
    win_pe_ctx *c = u->ctx;
    HANDLE n = GetClipboardData(fmt);
    if (!n || clip_gdi(fmt))
        return n;
    uint8_t picture32[16];
    int metafile = fmt == CF_METAFILEPICT || fmt == CF_DSPMETAFILEPICT;
    DWORD size;
    const uint8_t *p;
    if (metafile) {
        METAFILEPICT picture;
        if (!clip_read_metafile(n, &picture))
            return 0;
        pe_wr32(picture32, (uint32_t)picture.mm);
        pe_wr32(picture32 + 4, (uint32_t)picture.xExt);
        pe_wr32(picture32 + 8, (uint32_t)picture.yExt);
        pe_wr32(picture32 + 12, picture.hMF);
        size = sizeof(picture32);
        p = picture32;
    } else {
        size = GlobalSize(n);
        p = size ? GlobalLock(n) : NULL;
        if (!p)
            return 0;
    }
    int k = 0;
    while (k < PE_CLIPS - 1 && u->clip[k].mem && u->clip[k].fmt != fmt)
        k++;
    if (u->clip[k].mem)
        pe_heap_free(c, c->heap, u->clip[k].mem);
    uint32_t g = pe_heap_alloc(c, c->heap, size, 0);
    if (g)
        memcpy(win_pe_ptr(c->img, g, size), p, size);
    if (!metafile)
        GlobalUnlock(n);
    u->clip[k].fmt = fmt;
    u->clip[k].mem = g;
    return g;
}

/* the callbacks of native functions to the program's procedures: the
 * program, its procedure and argument (one at a time) */
static struct { win_pe_ctx *c; uint32_t proc, lp; } cb;

static void CALLBACK line_dda(int x, int y, LPARAM lp)
{
    (void)lp;
    const uint32_t args[3] = { (uint32_t)x, (uint32_t)y, cb.lp };
    win_pe_call(cb.c, cb.proc, args, 3, NULL, 0, NULL);
}

/* ENUMLOGFONTA (156 bytes) and NEWTEXTMETRICA (72) */
static int CALLBACK enum_font(const LOGFONT *lf, const TEXTMETRIC *tm, int type, LPARAM lp)
{
    (void)lp;
    uint8_t blob[228];
    memset(blob, 0, sizeof(blob));
    memcpy(blob, lf, sizeof(LOGFONT) < 60 ? sizeof(LOGFONT) : 60);
    memcpy(blob + 60, lf->lfFaceName, 32);
    pe_textmetric(tm, blob + 156);
    uint32_t at = win_pe_blob(cb.c, sizeof(blob));
    if (!at)
        return 0;
    const uint32_t args[4] = { at, at + 156, (uint32_t)type, cb.lp };
    return (int)win_pe_call(cb.c, cb.proc, args, 4, blob, sizeof(blob), NULL);
}

/* the program's points (POINT: two LONGs, as WINN's) and counts */
static const POINT *points(pe_args *a, uint32_t at, const int *counts, uint32_t n,
                           uint32_t *total)
{
    uint32_t t = 0;
    for (uint32_t i = 0; i < n; i++) {
        if (counts[i] < 0 || counts[i] > 0x10000)
            return NULL;
        t += (uint32_t)counts[i];
    }
    *total = t;
    return t ? (const POINT *)pe_buf(a, at, 8u * t) : NULL;
}

/* the best of an icon group's entries (GRPICONDIR: 6 bytes, 14 an
 * entry): 32x32, the most colours; its id */
static uint32_t icon_id(const uint8_t *d, uint32_t n, int cx, int cy)
{
    uint32_t count = n >= 6 ? pe_rd16(d + 4) : 0, best = 0;
    int score = -1;
    for (uint32_t i = 0; i < count && 6 + 14 * (i + 1) <= n; i++) {
        const uint8_t *e = d + 6 + 14 * i;
        int w = e[0] ? e[0] : 256, h = e[1] ? e[1] : 256;
        int bits = pe_rd16(e + 6) ? pe_rd16(e + 6) : 4;
        int s = (w == (cx ? cx : 32) && h == (cy ? cy : 32) ? 1000 : 0) + (bits <= 8 ? bits : 0);
        if (s > score) {
            score = s;
            best = pe_rd16(e + 12);
        }
    }
    return best;
}

static __attribute__((noinline)) int user_win32s(pe_args *a, pe_user *u, uint16_t service,
                                                 uint32_t *eax)
{
    win_pe_ctx *ctx = a->ctx;
    uint32_t v = 0;
    switch (service) {
    case PEF_PtInRect: {
        const RECT *r = (const RECT *)pe_buf(a, pe_arg(a, 0), sizeof(RECT));
        POINT p = { (int)pe_arg(a, 1), (int)pe_arg(a, 2) };
        v = r && PtInRect(r, p);
        break;
    }
    /* hooks */
    case PEF_SetWindowsHookExA:
        v = hook_add(u, (int)pe_arg(a, 0), pe_arg(a, 1));
        break;
    case PEF_SetWindowsHookA: {         /* the one before it, or a hook that does nothing */
        int type = (int)pe_arg(a, 0), i = hook_next(u, type, 0);
        uint32_t prev = i >= 0 ? hooks[i].proc : 0;
        v = hook_add(u, type, pe_arg(a, 1)) ? prev : 0;
        break;
    }
    case PEF_UnhookWindowsHookEx:
    case PEF_UnhookWindowsHook:
        for (int i = 0; i < PE_HOOKS; i++)
            if (hooks[i].u == u &&
                (service == PEF_UnhookWindowsHookEx ?
                 (pe_arg(a, 0) >> 16) == 0x484bu && hooks[i].id == (uint16_t)pe_arg(a, 0) :
                 hooks[i].type == (int)pe_arg(a, 0) && hooks[i].proc == pe_arg(a, 1))) {
                hooks[i].u = NULL;
                hooks_update();
                v = 1;
                break;
            }
        break;
    case PEF_CallNextHookEx: {
        uint32_t h = pe_arg(a, 0);
        int at = -1, i = -1;
        for (int k = 0; k < PE_HOOKS; k++)
            if (hooks[k].u == u && (h >> 16) == 0x484bu && hooks[k].id == (uint16_t)h)
                at = k;
        if (at >= 0)
            i = hook_next(u, hooks[at].type, hooks[at].id);
        if (i >= 0) {
            const uint32_t args[3] = { pe_arg(a, 1), pe_arg(a, 2), pe_arg(a, 3) };
            v = win_pe_call(ctx, hooks[i].proc, args, 3, NULL, 0, NULL);
        }
        break;
    }
    case PEF_CallMsgFilterA: {
        MSG m;
        v = msg_in(a, pe_arg(a, 0), &m) && CallMsgFilter(&m, (int)pe_arg(a, 1));
        break;
    }
    /* the clipboard */
    case PEF_SetClipboardData: v = clip_set(a, pe_arg(a, 0), pe_arg(a, 1)); break;
    case PEF_GetClipboardData: v = clip_get(u, pe_arg(a, 0)); break;
    /* the keyboard */
    case PEF_MapVirtualKeyA: v = user_map_key(pe_arg(a, 0), pe_arg(a, 1)); break;
    case PEF_VkKeyScanA:
        v = (uint32_t)(int32_t)(int16_t)user_char_key((unsigned char)pe_arg(a, 0));
        break;
    case PEF_ToAscii: {
        const BYTE *keys = (const BYTE *)pe_buf(a, pe_arg(a, 2), 256);
        uint8_t *out = (uint8_t *)pe_buf(a, pe_arg(a, 3), 2);
        unsigned char ch;
        if (keys && out && !(pe_arg(a, 1) & 0x8000u) && pe_arg(a, 0) < 256 &&
            user_key_char(keys, (int)pe_arg(a, 0), &ch)) {
            out[0] = ch;
            out[1] = 0;
            v = 1;
        }
        break;
    }
    case PEF_GetKeyNameTextA: {
        char name[32];
        int cap = (int)pe_arg(a, 2);
        int n = user_key_name((LONG)pe_arg(a, 0), name, cap < (int)sizeof(name) ? cap : (int)sizeof(name));
        char *d = cap > 0 ? (char *)pe_buf(a, pe_arg(a, 1), (uint32_t)n + 1u) : NULL;
        if (d) {
            memcpy(d, name, (size_t)n + 1);
            v = (uint32_t)n;
        }
        break;
    }
    case PEF_GetKeyboardType: {
        int which = (int)pe_arg(a, 0);
        v = which == 0 ? 4 : which == 2 ? 12 : 0;
        break;
    }
    case PEF_OemKeyScan: {
        int k = user_char_key((unsigned char)win_oem_to_ansi((uint8_t)pe_arg(a, 0)));
        UINT sc = k >= 0 ? user_map_key((UINT)k & 0xffu, 0) : 0;
        v = k < 0 || !sc ? 0xffffffffu : sc | (uint32_t)(((unsigned)k >> 8) & 1u) << 17;
        break;
    }
    case PEF_GetKBCodePage: v = 866; break;
    case PEF_GetKeyboardLayout: v = user_keyboard_layout() ? 0x04190419u : 0x04090409u; break;
    case PEF_GetKeyboardLayoutNameA: {
        char *d = (char *)pe_buf(a, pe_arg(a, 0), 9);
        if (d) {
            memcpy(d, user_keyboard_layout() ? "00000419" : "00000409", 9);
            v = 1;
        }
        break;
    }
    case PEF_CharToOemA:
    case PEF_OemToCharA:
    case PEF_CharToOemBuffA:
    case PEF_OemToCharBuffA: {
        int buff = service == PEF_CharToOemBuffA || service == PEF_OemToCharBuffA;
        int to_oem = service == PEF_CharToOemA || service == PEF_CharToOemBuffA;
        const char *s = buff ? (const char *)pe_buf(a, pe_arg(a, 0), pe_arg(a, 2)) : pe_str(a, pe_arg(a, 0));
        uint32_t n = buff ? pe_arg(a, 2) : s ? (uint32_t)strlen(s) + 1u : 0;
        uint8_t *d = s && n ? (uint8_t *)pe_buf(a, pe_arg(a, 1), n) : NULL;
        for (uint32_t i = 0; d && i < n; i++) {
            uint8_t c = (uint8_t)s[i];
            d[i] = to_oem ? win_ansi_to_oem(c) : win_oem_to_ansi(c);
        }
        v = 1;
        break;
    }
    /* icons, cursors, accelerators */
    case PEF_CopyIcon: v = CopyIcon(0, (HICON)pe_arg(a, 0)); break;
    case PEF_DestroyCursor: v = DestroyIcon((HICON)pe_arg(a, 0)); break;
    case PEF_GetIconInfo: {
        uint8_t *g = (uint8_t *)pe_buf(a, pe_arg(a, 1), 20);
        ICONINFO ii;
        if (g && GetIconInfo((HICON)pe_arg(a, 0), &ii)) {
            pe_wr32(g, (uint32_t)ii.fIcon);
            pe_wr32(g + 4, ii.xHotspot);
            pe_wr32(g + 8, ii.yHotspot);
            pe_wr32(g + 12, ii.hbmMask);
            pe_wr32(g + 16, ii.hbmColor);
            v = 1;
        }
        break;
    }
    case PEF_CreateIconFromResource:
    case PEF_CreateIconFromResourceEx: {
        uint32_t n = pe_arg(a, 1);
        const uint8_t *d = n > 4 ? (const uint8_t *)pe_buf(a, pe_arg(a, 0), n) : NULL;
        if (d)
            v = pe_arg(a, 2) ? win_icon_from_dib(d, n) :
                win_cursor_from_dib(d + 4, n - 4, pe_rd16(d), pe_rd16(d + 2));
        break;
    }
    case PEF_LookupIconIdFromDirectory:
    case PEF_LookupIconIdFromDirectoryEx: {
        const uint8_t *d = (const uint8_t *)pe_buf(a, pe_arg(a, 0), 6);
        uint32_t n = d ? 6u + 14u * pe_rd16(d + 4) : 0;
        d = n ? (const uint8_t *)pe_buf(a, pe_arg(a, 0), n) : NULL;
        int ex = service == PEF_LookupIconIdFromDirectoryEx;
        if (d)
            v = icon_id(d, n, ex ? (int)pe_arg(a, 2) : 0, ex ? (int)pe_arg(a, 3) : 0);
        break;
    }
    case PEF_CreateAcceleratorTableA: {
        int n = (int)pe_arg(a, 1);
        const uint8_t *d = n > 0 && n <= 256 ? (const uint8_t *)pe_buf(a, pe_arg(a, 0), 6u * (uint32_t)n) : NULL;
        ACCEL_N acc[256];
        for (int i = 0; d && i < n; i++) {
            acc[i].fVirt = (BYTE)(d[6 * i] & 0x1f);
            acc[i].key = pe_rd16(d + 6 * i + 2);
            acc[i].cmd = pe_rd16(d + 6 * i + 4);
        }
        v = d ? CreateAcceleratorTableN(acc, n) : 0;
        break;
    }
    case PEF_DestroyAcceleratorTable:
        for (int i = 0; i < PE_ACCELS; i++)
            if (u->accel[i] == (HACCEL)pe_arg(a, 0))
                u->accel[i] = 0;
        v = DestroyAcceleratorTableN((HACCEL)pe_arg(a, 0));
        break;
    /* windows and messages */
    case PEF_GrayStringA: {
        /* (HDC, HBRUSH, proc, LPARAM, n, x, y, cx, cy): the procedure draws,
         * or the string is drawn in the gray text colour */
        HDC dc = (HDC)pe_arg(a, 0);
        if (pe_arg(a, 2)) {
            const uint32_t args[3] = { dc, pe_arg(a, 3), pe_arg(a, 4) };
            v = win_pe_call(ctx, pe_arg(a, 2), args, 3, NULL, 0, NULL) != 0;
            break;
        }
        const char *s = pe_str(a, pe_arg(a, 3));
        if (!s)
            break;
        int n = (int)pe_arg(a, 4) ? (int)pe_arg(a, 4) : (int)strlen(s);
        COLORREF old = SetTextColor(dc, GetSysColor(COLOR_GRAYTEXT));
        int mode = SetBkMode(dc, TRANSPARENT);
        v = TextOut(dc, (int)pe_arg(a, 5), (int)pe_arg(a, 6), s, n);
        SetBkMode(dc, mode);
        SetTextColor(dc, old);
        break;
    }
    case PEF_SetSysColors: {
        int n = (int)pe_arg(a, 0);
        const int *idx = n > 0 && n < 64 ? (const int *)pe_buf(a, pe_arg(a, 1), 4u * (uint32_t)n) : NULL;
        const COLORREF *col = idx ? (const COLORREF *)pe_buf(a, pe_arg(a, 2), 4u * (uint32_t)n) : NULL;
        if (col) {
            SetSysColors(n, idx, col);
            v = 1;
        }
        break;
    }
    case PEF_TranslateMDISysAccel: {
        MSG m;
        v = msg_in(a, pe_arg(a, 1), &m) && TranslateMDISysAccel((HWND)pe_arg(a, 0), &m);
        break;
    }
    case PEF_ChildWindowFromPointEx: {
        POINT p = { (int)pe_arg(a, 1), (int)pe_arg(a, 2) };
        v = ChildWindowFromPointEx((HWND)pe_arg(a, 0), p, pe_arg(a, 3));
        break;
    }
    case PEF_DragDetect: {
        POINT p = { (int)pe_arg(a, 1), (int)pe_arg(a, 2) };
        v = DragDetect((HWND)pe_arg(a, 0), p);
        break;
    }
    case PEF_DrawTextExA: {
        int n = (int)pe_arg(a, 2);
        char *s = n >= 0 ? (char *)pe_buf(a, pe_arg(a, 1), (uint32_t)n + 1u) : (char *)pe_str(a, pe_arg(a, 1));
        RECT *r = (RECT *)pe_buf(a, pe_arg(a, 3), sizeof(RECT));
        DRAWTEXTPARAMS *p = pe_arg(a, 5) ? (DRAWTEXTPARAMS *)pe_buf(a, pe_arg(a, 5), 20) : NULL;
        if (s && r && !a->bad)
            v = (uint32_t)DrawTextEx((HDC)pe_arg(a, 0), s, n, r, pe_arg(a, 4), p);
        break;
    }
    case PEF_SendMessageTimeoutA: {
        uint32_t r = (uint32_t)send_native(a, SendMessage, NULL, (HWND)pe_arg(a, 0), pe_arg(a, 1),
                                           pe_arg(a, 2), pe_arg(a, 3));
        uint8_t *p = pe_arg(a, 6) ? (uint8_t *)pe_buf(a, pe_arg(a, 6), 4) : NULL;
        if (p)
            pe_wr32(p, r);
        v = 1;
        break;
    }
    case PEF_SendNotifyMessageA:
        send_native(a, SendMessage, NULL, (HWND)pe_arg(a, 0), pe_arg(a, 1), pe_arg(a, 2),
                    pe_arg(a, 3));
        v = 1;
        break;
    case PEF_GetWindowThreadProcessId: {
        HTASK t = IsWindow((HWND)pe_arg(a, 0)) ? GetWindowTask((HWND)pe_arg(a, 0)) : 0;
        uint8_t *p = pe_arg(a, 1) ? (uint8_t *)pe_buf(a, pe_arg(a, 1), 4) : NULL;
        if (p)
            pe_wr32(p, (uint32_t)t);
        v = (uint32_t)t;
        break;
    }
    case PEF_ExitWindowsEx:             /* EWX_REBOOT (2): the system started anew */
        v = ExitWindows((pe_arg(a, 0) & 2u) ? EW_REBOOTSYSTEM : 0, 0);
        break;
    case PEF_CascadeWindows:
    case PEF_TileWindows:
        if (service == PEF_CascadeWindows)
            CascadeChildWindows((HWND)pe_arg(a, 0), pe_arg(a, 1));
        else
            TileChildWindows((HWND)pe_arg(a, 0), pe_arg(a, 1));
        v = 1;
        break;
    case PEF_LoadMenuIndirectA: {
        uint32_t n = 4096;                  /* as much of it as there is */
        while (n > 4 && !win_pe_ptr(ctx->img, pe_arg(a, 0), n))
            n /= 2;
        v = menu_from((const uint8_t *)pe_buf(a, pe_arg(a, 0), n), n);
        break;
    }
    case PEF_MessageBoxIndirectA: {
        const uint8_t *p = (const uint8_t *)pe_buf(a, pe_arg(a, 0), 40);
        const char *text = p ? pe_str(a, pe_rd32(p + 12)) : NULL;
        const char *cap = p && pe_rd32(p + 16) ? pe_str(a, pe_rd32(p + 16)) : "Error";
        if (text && cap)
            v = (uint32_t)MessageBox((HWND)pe_rd32(p + 4), text, cap,
                                     pe_rd32(p + 20) & ~0x80u);    /* MB_USERICON */
        break;
    }
    case PEF_WaitForInputIdle: v = 0; break;
    /* GDI */
    case PEF_PolyPolygon:
    case PEF_PolyPolyline:
    case PEF_CreatePolyPolygonRgn: {
        int rgn = service == PEF_CreatePolyPolygonRgn;
        uint32_t n = pe_arg(a, rgn ? 2 : 3), total;
        const int *counts = n && n < 4096 ? (const int *)pe_buf(a, pe_arg(a, rgn ? 1 : 2), 4u * n) : NULL;
        const POINT *p = counts ? points(a, pe_arg(a, rgn ? 0 : 1), counts, n, &total) : NULL;
        if (!p)
            break;
        if (rgn) {
            v = CreatePolyPolygonRgn(p, counts, (int)n, (int)pe_arg(a, 3));
        } else if (service == PEF_PolyPolygon) {
            v = PolyPolygon((HDC)pe_arg(a, 0), p, counts, (int)n);
        } else {
            v = 1;
            for (uint32_t i = 0; i < n; p += counts[i++])
                v &= Polyline((HDC)pe_arg(a, 0), p, counts[i]) != 0;
        }
        break;
    }
    case PEF_EnumFontFamiliesA:
    case PEF_EnumFontsA: {
        const char *face = pe_arg(a, 1) ? pe_str(a, pe_arg(a, 1)) : NULL;
        if (a->bad || !pe_arg(a, 2))
            break;
        typeof(cb) saved = cb;
        cb.c = ctx;
        cb.proc = pe_arg(a, 2);
        cb.lp = pe_arg(a, 3);
        v = (uint32_t)(service == PEF_EnumFontsA ? EnumFonts : EnumFontFamilies)(
                (HDC)pe_arg(a, 0), face, enum_font, 0);
        cb = saved;
        break;
    }
    case PEF_LineDDA: {
        typeof(cb) saved = cb;
        cb.c = ctx;
        cb.proc = pe_arg(a, 4);
        cb.lp = pe_arg(a, 5);
        if (cb.proc)
            LineDDA((int)pe_arg(a, 0), (int)pe_arg(a, 1), (int)pe_arg(a, 2), (int)pe_arg(a, 3),
                    line_dda, 0);
        cb = saved;
        v = 1;
        break;
    }
    case PEF_GetClipRgn: {
        HRGN r = GetClipRgn((HDC)pe_arg(a, 0));
        v = r && CombineRgn((HRGN)pe_arg(a, 1), r, 0, RGN_COPY) != ERROR;
        break;
    }
    case PEF_GetGlyphOutlineA: {
        GLYPHMETRICS *gm = (GLYPHMETRICS *)pe_buf(a, pe_arg(a, 3), sizeof(GLYPHMETRICS));
        uint32_t n = pe_arg(a, 4);
        void *buf = n ? pe_buf(a, pe_arg(a, 5), n) : NULL;
        const MAT2 *m = (const MAT2 *)pe_buf(a, pe_arg(a, 6), sizeof(MAT2));
        v = gm && m && !a->bad ? GetGlyphOutline((HDC)pe_arg(a, 0), pe_arg(a, 1), pe_arg(a, 2),
                                                 gm, n, buf, m) : 0xffffffffu;
        break;
    }
    case PEF_ResetDCA: {                /* DEVMODEA: Windows 3.1's 68 bytes first */
        const DEVMODE *dm = pe_arg(a, 1) ? (const DEVMODE *)pe_buf(a, pe_arg(a, 1), 68) : NULL;
        v = a->bad ? 0 : (uint32_t)(uintptr_t)ResetDC((HDC)pe_arg(a, 0), dm);
        break;
    }
    case PEF_SetAbortProc:
        v = (uint32_t)pe_set_abort(ctx, (HDC)pe_arg(a, 0), pe_arg(a, 1));
        break;
    case PEF_Escape: {                  /* (HDC, int, int, LPCSTR in, LPVOID out) */
        HDC h = (HDC)pe_arg(a, 0);
        int esc = (int)pe_arg(a, 1), n = (int)pe_arg(a, 2);
        if (esc == SETABORTPROC) {      /* in: the procedure itself */
            v = pe_set_abort(ctx, h, pe_arg(a, 3)) > 0;
            break;
        }
        const char *in = pe_arg(a, 3) ? (const char *)pe_buf(a, pe_arg(a, 3), n > 0 ? (uint32_t)n : 1u)
                                      : NULL;
        void *out = pe_arg(a, 4) ? pe_buf(a, pe_arg(a, 4), 1) : NULL;
        v = a->bad ? 0 : (uint32_t)Escape(h, esc, n, in, out);
        break;
    }
    case PEF_StartDocA: {
        const uint8_t *g = (const uint8_t *)pe_buf(a, pe_arg(a, 1), 12);
        DOCINFO di;
        di.cbSize = sizeof(di);
        di.lpszDocName = g && pe_rd32(g + 4) ? pe_str(a, pe_rd32(g + 4)) : NULL;
        di.lpszOutput = g && pe_rd32(g + 8) ? pe_str(a, pe_rd32(g + 8)) : NULL;
        v = g && !a->bad ? (uint32_t)StartDoc((HDC)pe_arg(a, 0), &di) : 0xffffffffu;
        break;
    }
    case PEF_SetBrushOrgEx:
    case PEF_GetDCOrgEx: {
        int set = service == PEF_SetBrushOrgEx;
        uint32_t at = pe_arg(a, set ? 3 : 1);
        DWORD old = set ? SetBrushOrg((HDC)pe_arg(a, 0), (int)pe_arg(a, 1), (int)pe_arg(a, 2)) :
                    GetDCOrg((HDC)pe_arg(a, 0));
        uint8_t *p = at ? (uint8_t *)pe_buf(a, at, 8) : NULL;
        if (p) {
            pe_wr32(p, (uint32_t)(int32_t)(int16_t)LOWORD(old));
            pe_wr32(p + 4, (uint32_t)(int32_t)(int16_t)HIWORD(old));
        }
        v = 1;
        break;
    }
    case PEF_GetTextExtentExPointA: {
        int n = (int)pe_arg(a, 2);
        const char *s = n > 0 ? (const char *)pe_buf(a, pe_arg(a, 1), (uint32_t)n) : "";
        int *fit = pe_arg(a, 4) ? (int *)pe_buf(a, pe_arg(a, 4), 4) : NULL;
        int *dx = pe_arg(a, 5) && n > 0 ? (int *)pe_buf(a, pe_arg(a, 5), 4u * (uint32_t)n) : NULL;
        SIZE *sz = (SIZE *)pe_buf(a, pe_arg(a, 6), sizeof(SIZE));
        if (s && sz && !a->bad)
            v = GetTextExtentEx((HDC)pe_arg(a, 0), s, n, (int)pe_arg(a, 3), fit, dx, sz);
        break;
    }
    case PEF_CreateDIBPatternBrushPt: {
        /* the packed DIB as a native block, as Win16's function takes it */
        const uint8_t *h = (const uint8_t *)pe_buf(a, pe_arg(a, 0), 40);
        if (!h)
            break;
        uint32_t bits = pe_rd16(h + 14), colors = pe_rd32(h + 32);
        uint32_t w = pe_rd32(h + 4), ht = pe_rd32(h + 8);
        if (ht & 0x80000000u)
            ht = 0u - ht;
        if (!colors && bits <= 8)
            colors = 1u << bits;
        uint32_t size = pe_rd32(h) + colors * (pe_arg(a, 1) ? 2u : 4u) +
                        ((w * bits + 31u) / 32u) * 4u * ht;
        const uint8_t *d = w < 4096 && ht < 4096 ? (const uint8_t *)pe_buf(a, pe_arg(a, 0), size) : NULL;
        HGLOBAL g = d ? GlobalAlloc(GMEM_MOVEABLE, size) : 0;
        void *p = g ? GlobalLock(g) : NULL;
        if (p) {
            memcpy(p, d, size);
            GlobalUnlock(g);
            v = CreateDIBPatternBrush(g, pe_arg(a, 1));
        }
        if (g)
            GlobalFree(g);
        break;
    }
    case PEF_CreateBitmapIndirect: {
        const uint8_t *b = (const uint8_t *)pe_buf(a, pe_arg(a, 0), 24);
        if (!b)
            break;
        uint32_t wb = pe_rd32(b + 12), ht = pe_rd32(b + 8);
        const void *bits = pe_rd32(b + 20) && ht < 4096 ? pe_buf(a, pe_rd32(b + 20), wb * ht) : NULL;
        v = CreateBitmap((int)pe_rd32(b + 4), (int)ht, pe_rd16(b + 16), pe_rd16(b + 18), bits);
        break;
    }
    case PEF_ExtCreateRegion: {
        /* RGNDATAHEADER (32 bytes), then its rectangles */
        const uint8_t *h = (const uint8_t *)pe_buf(a, pe_arg(a, 2), 32);
        uint32_t n = h ? pe_rd32(h + 8) : 0;
        const uint8_t *r = h && n < 4096 ? (const uint8_t *)pe_buf(a, pe_arg(a, 2) + pe_rd32(h), 16u * n) : NULL;
        if (!h || (n && !r))
            break;
        HRGN rgn = CreateRectRgn(0, 0, 0, 0);
        for (uint32_t i = 0; rgn && i < n; i++) {
            HRGN one = CreateRectRgn((int)pe_rd32(r + 16 * i), (int)pe_rd32(r + 16 * i + 4),
                                     (int)pe_rd32(r + 16 * i + 8), (int)pe_rd32(r + 16 * i + 12));
            if (one) {
                CombineRgn(rgn, rgn, one, RGN_OR);
                DeleteObject(one);
            }
        }
        v = rgn;
        break;
    }
    default:
        return 0;
    }
    *eax = v;
    return 1;
}

/* the calls with buffers of their own: not in pe_user_api()'s frame,
 * which nested window procedures stack up */
static __attribute__((noinline)) int user_more(pe_args *a, pe_user *u, uint16_t service,
                                               uint32_t *eax)
{
    win_pe_ctx *ctx = a->ctx;
    uint32_t v = 0;
    switch (service) {
    case PEF_GetObjectA: {
        HGDIOBJ obj = (HGDIOBJ)pe_arg(a, 0);
        int32_t size = (int32_t)pe_arg(a, 1);
        uint32_t buf = pe_arg(a, 2);
        uint8_t tmp[sizeof(LOGFONT) + sizeof(BITMAP) + 16];
        int n = GetObject(obj, sizeof(tmp), tmp);
        if (n <= 0)
            break;
        uint8_t g[60];
        int gn = n;
        memset(g, 0, sizeof(g));
        if (n == (int)sizeof(BITMAP)) {     /* BITMAP: LONGs, WORDs, the bits */
            const BITMAP *b = (const BITMAP *)tmp;
            pe_wr32(g, (uint32_t)b->bmType);
            pe_wr32(g + 4, (uint32_t)b->bmWidth);
            pe_wr32(g + 8, (uint32_t)b->bmHeight);
            pe_wr32(g + 12, (uint32_t)b->bmWidthBytes);
            pe_wr16(g + 16, b->bmPlanes);
            pe_wr16(g + 18, b->bmBitsPixel);
            gn = 24;
        } else {
            memcpy(g, tmp, (size_t)(n < 60 ? n : 60));
            gn = n < 60 ? n : 60;
        }
        if (!buf) {
            v = (uint32_t)gn;
            break;
        }
        if (size < gn)
            gn = size;
        uint8_t *p = gn > 0 ? (uint8_t *)pe_buf(a, buf, (uint32_t)gn) : NULL;
        if (p) {
            memcpy(p, g, (size_t)gn);
            v = (uint32_t)gn;
        }
        break;
    }
    case PEF_GetTextMetricsA: {
        uint8_t *g = (uint8_t *)pe_buf(a, pe_arg(a, 1), 56);
        TEXTMETRIC tm;
        if (g && GetTextMetrics((HDC)pe_arg(a, 0), &tm)) {
            pe_textmetric(&tm, g);
            v = 1;
        }
        break;
    }
    case PEF_MsgWaitForMultipleObjects: {
        /* (count, handles, all, time, events): an object set, or input */
        const uint32_t n = pe_arg(a, 0), all = pe_arg(a, 2);
        const uint8_t *hs = n && n < 64 ? (const uint8_t *)pe_buf(a, pe_arg(a, 1), 4u * n) : NULL;
        uint32_t ms = pe_arg(a, 3);
        DWORD start = GetTickCount();
        MSG m;
        for (;;) {
            uint32_t set = 0;
            v = n;                          /* WAIT_OBJECT_0 + k, + n: input */
            for (uint32_t k = 0; hs && k < n; k++)
                if (pe_signaled(ctx, pe_rd32(hs + 4 * k), !all) > 0) {
                    set++;
                    if (!all) {
                        v = k;
                        break;
                    }
                }
            const int input = PeekMessage(&m, 0, 0, 0, PM_NOREMOVE);
            if (all ? input && set == n : v < n || input) {
                for (uint32_t k = 0; hs && all && k < n; k++)
                    pe_signaled(ctx, pe_rd32(hs + 4 * k), 1);
                if (all)
                    v = 0;
                break;
            }
            if (ms != 0xffffffffu && GetTickCount() - start >= ms) {
                v = 0x102;
                break;
            }
            if (ctx->yield && ctx->yield()) {
                ctx->stopped = 1;
                return WINX86_SERVICE_EXIT;
            }
        }
        break;
    }
    case PEF_GetClassInfoA:
        v = class_info(a, u, pe_arg(a, 0), pe_arg(a, 1), (uint8_t *)pe_buf(a, pe_arg(a, 2), 40));
        break;
    case PEF_GetClassInfoExA: {
        uint8_t *g = (uint8_t *)pe_buf(a, pe_arg(a, 2), 48);
        v = g && class_info(a, u, pe_arg(a, 0), pe_arg(a, 1), g + 4);
        if (v)
            pe_wr32(g + 44, pe_rd32(g + 24));        /* hIconSm: the icon */
        break;
    }
    case PEF_UnregisterClassA: {
        uint32_t n = pe_arg(a, 0);
        char cname[64];
        const char *c = n < 0x10000u ? (GetAtomName((ATOM)n, cname, sizeof(cname)) ? cname : NULL)
                                     : pe_str(a, n);
        if (!c)
            break;
        int k = own_class(u, c);
        v = UnregisterClass(c, pe_instance(ctx, pe_arg(a, 1)));
        if (v && k >= 0)
            u->cls[k].proc = 0;
        break;
    }
    default:
        return user_win32s(a, u, service, eax);
    }
    *eax = v;
    return 1;
}

int pe_user_api(pe_args *a, uint16_t service, uint32_t *eax)
{
    win_pe_ctx *ctx = a->ctx;
    pe_user *u = ctx->user;
    if (!u)
        return 0;
    uint32_t v = 0;
    if (service >= WIN_PE_SERVICE_WING && service < WIN_PE_SERVICE_WING + WING_FNS)
        return wing(a, u, service - WIN_PE_SERVICE_WING, eax);
    if (service >= WIN_PE_SERVICE_NATIVE && service < WIN_PE_SERVICE_NATIVE + WIN_PE_NATIVE_PROCS) {
        WNDPROC p = u->native[service - WIN_PE_SERVICE_NATIVE];
        *eax = p ? (uint32_t)send_native(a, NULL, p, (HWND)pe_arg(a, 0), pe_arg(a, 1),
                                         pe_arg(a, 2), pe_arg(a, 3)) : 0;
        return 1;
    }
    switch (service) {
    case PEF_MessageBoxA: {
        const char *text = pe_str(a, pe_arg(a, 1));
        const char *cap = pe_arg(a, 2) ? pe_str(a, pe_arg(a, 2)) : "Error";
        if (!a->bad)
            v = (uint32_t)MessageBox((HWND)pe_arg(a, 0), text ? text : "", cap ? cap : "",
                                     pe_arg(a, 3));
        break;
    }
    case PEF_RegisterClassA: v = register_class(a, u, pe_arg(a, 0)); break;
    case PEF_RegisterClassExA: v = register_class(a, u, pe_arg(a, 0) + 4u); break;
    case PEF_CreateWindowExA: v = create_window(a, u); break;
    case PEF_DefWindowProcA:
        v = (uint32_t)send_native(a, DefWindowProc, NULL, (HWND)pe_arg(a, 0), pe_arg(a, 1),
                                  pe_arg(a, 2), pe_arg(a, 3));
        break;
    case PEF_DefFrameProcA:                 /* (frame, client, message, wParam, lParam) */
        frame_client = (HWND)pe_arg(a, 1);
        v = (uint32_t)send_native(a, def_frame, NULL, (HWND)pe_arg(a, 0), pe_arg(a, 2),
                                  pe_arg(a, 3), pe_arg(a, 4));
        break;
    case PEF_DefMDIChildProcA:
        v = (uint32_t)send_native(a, DefMDIChildProc, NULL, (HWND)pe_arg(a, 0), pe_arg(a, 1),
                                  pe_arg(a, 2), pe_arg(a, 3));
        break;
    case PEF_DefDlgProcA:
        v = (uint32_t)send_native(a, DefDlgProc, NULL, (HWND)pe_arg(a, 0), pe_arg(a, 1),
                                  pe_arg(a, 2), pe_arg(a, 3));
        break;
    case PEF_CallWindowProcA: {
        uint32_t proc = pe_arg(a, 0);
        WNDPROC native = token_native(u, proc);
        if (native) {
            v = (uint32_t)send_native(a, NULL, native, (HWND)pe_arg(a, 1), pe_arg(a, 2),
                                      pe_arg(a, 3), pe_arg(a, 4));
        } else if (proc) {
            const uint32_t args[4] = { pe_arg(a, 1), pe_arg(a, 2), pe_arg(a, 3), pe_arg(a, 4) };
            v = win_pe_call(ctx, proc, args, 4, NULL, 0, NULL);
        }
        break;
    }
    case PEF_SendMessageA:
        v = (uint32_t)send_native(a, SendMessage, NULL, (HWND)pe_arg(a, 0), pe_arg(a, 1),
                                  pe_arg(a, 2), pe_arg(a, 3));
        break;
    case PEF_SendDlgItemMessageA: {
        HWND item = GetDlgItem((HWND)pe_arg(a, 0), (int)pe_arg(a, 1));
        v = item ? (uint32_t)send_native(a, SendMessage, NULL, item, pe_arg(a, 2), pe_arg(a, 3),
                                         pe_arg(a, 4)) : 0;
        break;
    }
    case PEF_PostMessageA:
    case PEF_PostThreadMessageA: {
        HWND h = service == PEF_PostMessageA ? (HWND)pe_arg(a, 0) : 0;
        UINT m = pe_arg(a, 1);
        uint32_t w = pe_arg(a, 2), l = pe_arg(a, 3);
        to_native(ctl_kind(h), &m, &w, &l);
        v = PostMessage(h, m, (WPARAM)w, (LPARAM)l);
        break;
    }
    case PEF_PostQuitMessage: PostQuitMessage((int)pe_arg(a, 0)); v = 0; break;
    case PEF_GetMessageA:
    case PEF_PeekMessageA: {
        MSG m;
        uint32_t p = pe_arg(a, 0);
        if (!pe_buf(a, p, 28))
            break;
        UINT first = pe_arg(a, 2), last = pe_arg(a, 3);
        v = service == PEF_GetMessageA
            ? (uint32_t)GetMessage(&m, (HWND)pe_arg(a, 1), first, last)
            : (uint32_t)PeekMessage(&m, (HWND)pe_arg(a, 1), first, last, pe_arg(a, 4));
        if (v || service == PEF_GetMessageA)
            msg_out(a, p, &m);
        if (!alive(u) && ctx->stopped) {
            *eax = 0;
            return WINX86_SERVICE_EXIT;
        }
        break;
    }
    case PEF_TranslateMessage: {
        MSG m;
        v = msg_in(a, pe_arg(a, 0), &m) && TranslateMessage(&m);
        break;
    }
    case PEF_DispatchMessageA: {
        MSG m;
        if (msg_in(a, pe_arg(a, 0), &m))
            v = (uint32_t)DispatchMessage(&m);
        break;
    }
    case PEF_IsDialogMessageA: {
        MSG m;
        v = msg_in(a, pe_arg(a, 1), &m) && IsDialogMessage((HWND)pe_arg(a, 0), &m);
        break;
    }
    case PEF_TranslateAcceleratorA: {
        MSG m;
        v = msg_in(a, pe_arg(a, 2), &m) &&
            TranslateAccelerator((HWND)pe_arg(a, 0), (HACCEL)pe_arg(a, 1), &m);
        break;
    }
    case PEF_GetMessagePos: v = GetMessagePos(); break;
    case PEF_WaitMessage: WaitMessage(); v = 1; break;
    case PEF_BeginPaint: {
        HWND h = (HWND)pe_arg(a, 0);
        uint8_t *g = (uint8_t *)pe_buf(a, pe_arg(a, 1), 64);
        int i = 0;
        while (i < PE_PAINTS && u->paint[i].hwnd && u->paint[i].hwnd != h)
            i++;
        if (!g || i == PE_PAINTS)
            break;
        u->paint[i].hwnd = h;
        HDC dc = BeginPaint(h, &u->paint[i].ps);
        memset(g, 0, 64);
        pe_wr32(g, dc);
        pe_wr32(g + 4, (uint32_t)u->paint[i].ps.fErase);
        memcpy(g + 8, &u->paint[i].ps.rcPaint, 16);
        v = dc;
        break;
    }
    case PEF_EndPaint: {
        HWND h = (HWND)pe_arg(a, 0);
        for (int i = 0; i < PE_PAINTS; i++)
            if (u->paint[i].hwnd == h) {
                EndPaint(h, &u->paint[i].ps);
                u->paint[i].hwnd = 0;
                v = 1;
                break;
            }
        break;
    }
    case PEF_GetWindowLongA: v = window_long(a, u, 0); break;
    case PEF_SetWindowLongA: v = window_long(a, u, 1); break;
    case PEF_GetClassLongA:
    case PEF_SetClassLongA: {
        HWND h = (HWND)pe_arg(a, 0);
        int index = (int)pe_arg(a, 1);
        if (index == -24) {                 /* GCL_WNDPROC */
            char name[64];
            GetClassName(h, name, sizeof(name));
            int k = own_class(u, name);
            if (k >= 0) {
                v = u->cls[k].proc;
                if (service == PEF_SetClassLongA)
                    u->cls[k].proc = pe_arg(a, 2);
            } else {
                v = native_token(u, (WNDPROC)(intptr_t)GetClassLong(h, index));
            }
        } else if (index == -16) {          /* GCL_HMODULE */
            v = u->ctx->img->mod[0].base;
        } else {
            v = service == PEF_SetClassLongA ? (uint32_t)SetClassLong(h, index, (LONG)pe_arg(a, 2))
                                             : (uint32_t)GetClassLong(h, index);
            if (index <= -10 && index >= -14 && service == PEF_GetClassLongA)
                v = GetClassWord(h, index); /* the brush, cursor, icon */
        }
        break;
    }
    case PEF_SetTimer: {
        HWND h = (HWND)pe_arg(a, 0);
        UINT id = pe_arg(a, 1);
        uint32_t proc = pe_arg(a, 3);
        if (!proc) {
            v = SetTimer(h, id, pe_arg(a, 2), NULL);
            break;
        }
        int i = 0;
        while (i < PE_TIMERS && u->timer[i].proc &&
               !(u->timer[i].hwnd == h && u->timer[i].id == id))
            i++;
        if (i == PE_TIMERS)
            break;
        v = SetTimer(h, id, pe_arg(a, 2), pe_timerproc);
        if (v) {
            u->timer[i].hwnd = h;
            u->timer[i].id = h ? id : v;
            u->timer[i].proc = proc;
        }
        break;
    }
    case PEF_KillTimer: {
        HWND h = (HWND)pe_arg(a, 0);
        UINT id = pe_arg(a, 1);
        for (int i = 0; i < PE_TIMERS; i++)
            if (u->timer[i].proc && u->timer[i].hwnd == h && u->timer[i].id == id)
                u->timer[i].proc = 0;
        v = KillTimer(h, id);
        break;
    }
    case PEF_LoadIconA:
    case PEF_LoadCursorA:
    case PEF_LoadBitmapA: {
        uint32_t inst = pe_arg(a, 0), n = pe_arg(a, 1);
        const char *name = n < 0x10000u ? (const char *)(uintptr_t)n : pe_str(a, n);
        int kind = service == PEF_LoadIconA ? 2 : service == PEF_LoadCursorA ? 1 : 3;
        if (a->bad)
            break;
        if (!inst)
            v = kind == 2 ? LoadIcon(0, name) : kind == 1 ? LoadCursor(0, name) :
                (uint32_t)user_obm_bitmap((int)(uintptr_t)name);
        else
            v = load_image(a, u, kind, res_module(a, inst), name);
        break;
    }
    case PEF_LoadImageA: {
        uint32_t inst = pe_arg(a, 0), n = pe_arg(a, 1), type = pe_arg(a, 2);
        const char *name = n < 0x10000u ? (const char *)(uintptr_t)n : pe_str(a, n);
        if (a->bad || type > 2)
            break;
        int kind = type == 0 ? 3 : type == 1 ? 2 : 1;
        if (pe_arg(a, 5) & 0x10u)           /* LR_LOADFROMFILE */
            v = type == 0 ? 0 : win_image_file(name, type == 2);
        else if (!inst)
            v = kind == 2 ? LoadIcon(0, name) : kind == 1 ? LoadCursor(0, name) :
                (uint32_t)user_obm_bitmap((int)(uintptr_t)name);
        else
            v = load_image(a, u, kind, res_module(a, inst), name);
        break;
    }
    case PEF_LoadMenuA: {
        uint32_t n = pe_arg(a, 1);
        const char *name = n < 0x10000u ? (const char *)(uintptr_t)n : pe_str(a, n);
        if (!a->bad)
            v = load_menu(a, res_module(a, pe_arg(a, 0)), name);
        break;
    }
    case PEF_LoadAcceleratorsA: {
        uint32_t n = pe_arg(a, 1);
        const char *name = n < 0x10000u ? (const char *)(uintptr_t)n : pe_str(a, n);
        if (!a->bad)
            v = load_accelerators(a, u, res_module(a, pe_arg(a, 0)), name);
        break;
    }
    case PEF_LoadStringA:
        v = load_string(a, res_module(a, pe_arg(a, 0)), pe_arg(a, 1) & 0xffffu, pe_arg(a, 2),
                        (int32_t)pe_arg(a, 3));
        break;
    case PEF_DialogBoxParamA:
    case PEF_CreateDialogParamA: {
        uint32_t n = pe_arg(a, 1), size;
        const char *name = n < 0x10000u ? (const char *)(uintptr_t)n : pe_str(a, n);
        int m = res_module(a, pe_arg(a, 0));
        const uint8_t *d = a->bad ? NULL : resource(a, m, RT_DIALOG_, name, &size);
        int r = dialog(a, u, m, d, d ? size : 0, (HWND)pe_arg(a, 2), pe_arg(a, 3),
                       pe_arg(a, 4), service == PEF_CreateDialogParamA, NULL);
        v = service == PEF_CreateDialogParamA && r < 0 ? 0 : (uint32_t)r;
        break;
    }
    case PEF_DialogBoxIndirectParamA:
    case PEF_CreateDialogIndirectParamA: {
        const uint8_t *d = (const uint8_t *)pe_buf(a, pe_arg(a, 1), 18);
        win_pe_mem *mem = d ? win_pe_mem_of(ctx->img, pe_arg(a, 1)) : NULL;
        uint32_t size = mem ? mem->base + mem->size - pe_arg(a, 1) : 0;
        if (size > 0x10000u)
            size = 0x10000u;
        int r = dialog(a, u, res_module(a, pe_arg(a, 0)), d, size, (HWND)pe_arg(a, 2),
                       pe_arg(a, 3), pe_arg(a, 4), service == PEF_CreateDialogIndirectParamA,
                       NULL);
        v = service == PEF_CreateDialogIndirectParamA && r < 0 ? 0 : (uint32_t)r;
        break;
    }
    case PEF_wsprintfA:
    case PEF_wvsprintfA: {
        uint32_t buf = pe_arg(a, 0);
        const char *fmt = pe_str(a, pe_arg(a, 1));
        uint32_t list = service == PEF_wsprintfA ? a->esp + 12u : pe_arg(a, 2);
        char out[1025];
        if (!fmt)
            break;
        v = pe_format(a, out, sizeof(out), fmt, list, 0);
        char *p = (char *)pe_buf(a, buf, v + 1u);
        if (p)
            memcpy(p, out, v + 1u);
        break;
    }
    case PEF_CharUpperA:
    case PEF_CharLowerA: {
        uint32_t p = pe_arg(a, 0);
        int up = service == PEF_CharUpperA;
        if (p < 0x10000u) {                 /* a character */
            char c[2] = { (char)p, 0 };
            if (up) AnsiUpperBuff(c, 1); else AnsiLowerBuff(c, 1);
            v = (uint8_t)c[0];
            break;
        }
        char *s = (char *)pe_str(a, p);
        if (s) {
            if (up) AnsiUpperBuff(s, (UINT)strlen(s)); else AnsiLowerBuff(s, (UINT)strlen(s));
        }
        v = p;
        break;
    }
    case PEF_CharUpperBuffA:
    case PEF_CharLowerBuffA: {
        uint32_t n = pe_arg(a, 1);
        char *s = n ? (char *)pe_buf(a, pe_arg(a, 0), n) : NULL;
        if (s) {
            if (service == PEF_CharUpperBuffA) AnsiUpperBuff(s, n); else AnsiLowerBuff(s, n);
        }
        v = s ? n : 0;
        break;
    }
    case PEF_EnumWindows:
    case PEF_EnumChildWindows: {
        int child = service == PEF_EnumChildWindows;
        enum_ctx e = { u, pe_arg(a, child), pe_arg(a, child + 1) };
        v = child ? EnumChildWindows((HWND)pe_arg(a, 0), pe_enumproc, (LPARAM)(uintptr_t)&e)
                  : EnumWindows(pe_enumproc, (LPARAM)(uintptr_t)&e);
        break;
    }
    case PEF_GetWindowTextA: {
        int32_t max = (int32_t)pe_arg(a, 2);
        char *s = max > 0 ? (char *)pe_buf(a, pe_arg(a, 1), (uint32_t)max) : NULL;
        v = s ? (uint32_t)GetWindowText((HWND)pe_arg(a, 0), s, max) : 0;
        break;
    }
    case PEF_WindowFromPoint: {
        POINT pt = { (int)pe_arg(a, 0), (int)pe_arg(a, 1) };
        v = WindowFromPoint(pt);
        break;
    }
    case PEF_ChildWindowFromPoint: {
        POINT pt = { (int)pe_arg(a, 1), (int)pe_arg(a, 2) };
        v = ChildWindowFromPoint((HWND)pe_arg(a, 0), pt);
        break;
    }
    case PEF_MapWindowPoints: {
        uint32_t n = pe_arg(a, 3);
        POINT *p = n ? (POINT *)pe_buf(a, pe_arg(a, 2), 8u * n) : NULL;
        if (p) {
            POINT o = { 0, 0 };
            MapWindowPoints((HWND)pe_arg(a, 0), (HWND)pe_arg(a, 1), p, n);
            MapWindowPoints((HWND)pe_arg(a, 0), (HWND)pe_arg(a, 1), &o, 1);
            v = LONG2(o.x, o.y);
        }
        break;
    }
    case PEF_GetWindowPlacement:
    case PEF_SetWindowPlacement: {
        WINDOWPLACEMENT *p = (WINDOWPLACEMENT *)pe_buf(a, pe_arg(a, 1), sizeof(WINDOWPLACEMENT));
        if (p)
            v = service == PEF_GetWindowPlacement ? GetWindowPlacement((HWND)pe_arg(a, 0), p)
                                                  : SetWindowPlacement((HWND)pe_arg(a, 0), p);
        break;
    }
    case PEF_SystemParametersInfoA: {
        uint32_t p = pe_arg(a, 2);
        void *buf = p ? pe_buf(a, p, 4) : NULL;
        if (!a->bad)
            v = SystemParametersInfo(pe_arg(a, 0), pe_arg(a, 1), buf ? buf : (void *)(uintptr_t)p,
                                     pe_arg(a, 3));
        break;
    }

    /* GDI */
    case PEF_GetStockObject: v = GetStockObject((int)pe_arg(a, 0)); break;
    case PEF_TextOutA:
    case PEF_ExtTextOutA: {
        int ext = service == PEF_ExtTextOutA;
        int32_t n = (int32_t)pe_arg(a, ext ? 6 : 4);
        const char *s = n > 0 ? (const char *)pe_buf(a, pe_arg(a, ext ? 5 : 3), (uint32_t)n) : "";
        if (!s)
            break;
        if (!ext) {
            v = TextOut((HDC)pe_arg(a, 0), (int)pe_arg(a, 1), (int)pe_arg(a, 2), s, n);
            break;
        }
        const RECT *rc = pe_arg(a, 4) ? (const RECT *)pe_buf(a, pe_arg(a, 4), 16) : NULL;
        const int *dx = pe_arg(a, 7) && n > 0 ? (const int *)pe_buf(a, pe_arg(a, 7), 4u * (uint32_t)n) : NULL;
        if (!a->bad)
            v = ExtTextOut((HDC)pe_arg(a, 0), (int)pe_arg(a, 1), (int)pe_arg(a, 2), pe_arg(a, 3),
                           rc, s, (UINT)(n > 0 ? n : 0), dx);
        break;
    }
    case PEF_GetTextExtentPoint32A:
    case PEF_GetTextExtentPointA: {
        int32_t n = (int32_t)pe_arg(a, 2);
        const char *s = n > 0 ? (const char *)pe_buf(a, pe_arg(a, 1), (uint32_t)n) : "";
        SIZE *sz = (SIZE *)pe_buf(a, pe_arg(a, 3), 8);
        if (s && sz)
            v = GetTextExtentPoint((HDC)pe_arg(a, 0), s, n > 0 ? n : 0, sz);
        break;
    }
    case PEF_CreateFontIndirectA: {
        const LOGFONT *lf = (const LOGFONT *)pe_buf(a, pe_arg(a, 0), sizeof(LOGFONT));
        v = lf ? CreateFontIndirect(lf) : 0;
        break;
    }
    case PEF_CreateDIBSection: {
        uint8_t *bp = (uint8_t *)pe_buf(a, pe_arg(a, 3), 4);
        v = dib_create(a, u, (HDC)pe_arg(a, 0), pe_arg(a, 1), pe_arg(a, 2) == 1, bp);
        break;
    }
    case PEF_SelectObject: {
        HDC dc = (HDC)pe_arg(a, 0);
        HGDIOBJ obj = (HGDIOBJ)pe_arg(a, 1);
        v = SelectObject(dc, obj);
        int bitmap = win_handle_type(obj) == WOBJ_BITMAP;   /* (a pen, a brush ...: not) */
        for (int i = 0; v && bitmap && i < PE_DIBS; i++) {
            if (u->dib[i].h && u->dib[i].dc == dc)
                u->dib[i].dc = 0;           /* another one there now */
            if (u->dib[i].h && u->dib[i].h == obj)
                u->dib[i].dc = dc;
        }
        break;
    }
    case PEF_DeleteObject: {
        HGDIOBJ obj = (HGDIOBJ)pe_arg(a, 0);
        for (int i = 0; i < PE_DIBS; i++)
            if (u->dib[i].h && u->dib[i].h == obj) {
                pe_heap_free(ctx, ctx->heap, u->dib[i].bits);
                u->dib[i].h = 0;
            }
        v = DeleteObject(obj);
        break;
    }
    case PEF_BitBlt:
        dib_sync(u, (HDC)pe_arg(a, 5));
        v = BitBlt((HDC)pe_arg(a, 0), (int)pe_arg(a, 1), (int)pe_arg(a, 2), (int)pe_arg(a, 3),
                   (int)pe_arg(a, 4), (HDC)pe_arg(a, 5), (int)pe_arg(a, 6), (int)pe_arg(a, 7),
                   pe_arg(a, 8));
        break;
    case PEF_StretchBlt:
        dib_sync(u, (HDC)pe_arg(a, 5));
        v = StretchBlt((HDC)pe_arg(a, 0), (int)pe_arg(a, 1), (int)pe_arg(a, 2), (int)pe_arg(a, 3),
                       (int)pe_arg(a, 4), (HDC)pe_arg(a, 5), (int)pe_arg(a, 6), (int)pe_arg(a, 7),
                       (int)pe_arg(a, 8), (int)pe_arg(a, 9), pe_arg(a, 10));
        break;
    case PEF_SetDIBColorTable:
    case PEF_GetDIBColorTable:
        v = dib_colors(a, u, (HDC)pe_arg(a, 0), pe_arg(a, 1), pe_arg(a, 2), pe_arg(a, 3),
                       service == PEF_SetDIBColorTable);
        break;
    default:
        return user_more(a, u, service, eax);
    }
    *eax = v;
    return 1;
}
#endif
