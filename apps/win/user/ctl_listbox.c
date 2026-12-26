/*
 * ctl_listbox.c - LISTBOX window class.
 *
 * One selection, LBS_MULTIPLESEL and LBS_EXTENDEDSEL; one column, scrolled
 * by items (WS_VSCROLL) and, where LB_SETHORIZONTALEXTENT asks, by pixels
 * (WS_HSCROLL), or LBS_MULTICOLUMN, scrolled by columns; strings with tabs
 * (LBS_USETABSTOPS); items the owner draws, all of a height or each of its
 * own. A combo box's list draws and compares as the combo box: its owner is
 * the combo box's parent.
 *
 * Copyright (c) 2026 murm386 contributors. MIT License.
 */
#include <string.h>
#include "user.h"

void *user_ctl_data(HWND h);
void  user_ctl_set_data(HWND h, void *p);

typedef struct {
    char    *s;
    DWORD    data;
    uint16_t h;                 /* LBS_OWNERDRAWVARIABLE: its height */
    uint8_t  sel;
} lbitem;

typedef struct {
    lbitem *items;
    int     n, cap;
    int     top, cur, caret, anchor;
    int     ih;                 /* a line's height */
    int     colw;               /* LBS_MULTICOLUMN: a column's width */
    int     hext, xoff;         /* the horizontal extent, the pixels scrolled */
    int    *tabs, ntabs;        /* LB_SETTABSTOPS', pixels */
    HWND    combo;              /* the combo box whose list it is */
    uint8_t focus, tracking;
    uint8_t has_vs, has_hs;     /* created with WS_VSCROLL, WS_HSCROLL */
    uint8_t add_mode;           /* extended: Shift+F8, the selection kept */
    uint8_t drag_sel;           /* extended: what a drag makes of the items */
    uint8_t in_scroll;
} wlist;

#define TRACK_TIMER 0x7c01

HWND user_list_combo;           /* the combo box now creating its list */

static DWORD lstyle(HWND h) { return (DWORD)GetWindowLong(h, GWL_STYLE); }
static int multisel(HWND h) { return (lstyle(h) & (LBS_MULTIPLESEL | LBS_EXTENDEDSEL)) != 0; }
static int extended(HWND h) { return (lstyle(h) & LBS_EXTENDEDSEL) != 0; }
static int columns(HWND h) { return (lstyle(h) & LBS_MULTICOLUMN) != 0; }
static int own_draw(HWND h)
{
    return (lstyle(h) & (LBS_OWNERDRAWFIXED | LBS_OWNERDRAWVARIABLE)) != 0;
}
static int own_heights(HWND h)
{
    return (lstyle(h) & (LBS_OWNERDRAWVARIABLE | LBS_MULTICOLUMN)) == LBS_OWNERDRAWVARIABLE;
}
static int data_items(HWND h) { return own_draw(h) && !(lstyle(h) & LBS_HASSTRINGS); }

/* ---------------------------------------------------------------- the owner */

/* who draws, measures and compares: the parent, a combo box's */
static HWND owner(HWND h, wlist *l, HWND *item, int *id, int *type)
{
    wwnd *w = user_wnd(l->combo ? l->combo : h);
    *item = l->combo ? l->combo : h;
    *type = l->combo ? ODT_COMBOBOX : ODT_LISTBOX;
    *id = w ? (int)w->id : 0;
    return w && w->parent && w->parent != U.desktop ? w->parent->h : 0;
}

static int measure(HWND h, wlist *l, int i, int height)
{
    MEASUREITEMSTRUCT m = { 0 };
    HWND item;
    int id, type;
    HWND p = owner(h, l, &item, &id, &type);
    if (!p)
        return height;
    m.CtlType = (UINT)type;
    m.CtlID = (UINT)id;
    m.itemID = (UINT)i;
    m.itemHeight = (UINT)height;
    m.itemData = i >= 0 && i < l->n ? l->items[i].data : 0;
    SendMessage(p, WM_MEASUREITEM, (WPARAM)id, (LPARAM)(uintptr_t)&m);
    return m.itemHeight > 0 && m.itemHeight <= 0x7fff ? (int)m.itemHeight : height;
}

static void measure_fixed(HWND h, wlist *l)
{
    if (own_draw(h) && !own_heights(h))
        l->ih = measure(h, l, l->combo ? 0 : -1, l->ih);
}

/* WM_DELETEITEM: an owner-drawn item goes */
static void item_gone(HWND h, wlist *l, int i)
{
    HWND item;
    int id, type;
    HWND p = own_draw(h) ? owner(h, l, &item, &id, &type) : 0;
    if (!p)
        return;
    DELETEITEMSTRUCT d = { 0 };
    d.CtlType = (UINT)type;
    d.CtlID = (UINT)id;
    d.itemID = (UINT)i;
    d.hwndItem = item;
    d.itemData = l->items[i].data;
    SendMessage(p, WM_DELETEITEM, (WPARAM)id, (LPARAM)(uintptr_t)&d);
}

/* items a and b (their data) in the owner's order: < 0, 0, > 0 */
static int compare(HWND h, wlist *l, int ia, DWORD a, int ib, DWORD b)
{
    HWND item;
    int id, type;
    HWND p = owner(h, l, &item, &id, &type);
    if (!p)
        return 0;
    COMPAREITEMSTRUCT c = { 0 };
    c.CtlType = (UINT)type;
    c.CtlID = (UINT)id;
    c.hwndItem = item;
    c.itemID1 = (UINT)ia;
    c.itemData1 = a;
    c.itemID2 = (UINT)ib;
    c.itemData2 = b;
    return (int16_t)SendMessage(p, WM_COMPAREITEM, (WPARAM)id, (LPARAM)(uintptr_t)&c);
}

/* the list may be gone after it */
static void notify(HWND h, int code)
{
    if (!(lstyle(h) & LBS_NOTIFY) && code != LBN_ERRSPACE)
        return;
    wwnd *w = user_wnd(h);
    if (w && w->parent && w->parent != U.desktop)
        SendMessage(w->parent->h, WM_COMMAND, w->id, MAKELPARAM(h, code));
}

/* ---------------------------------------------------------------- places */

static int item_height(HWND h, wlist *l, int i)
{
    return own_heights(h) && i >= 0 && i < l->n && l->items[i].h ? l->items[i].h : l->ih;
}

/* the lines of a column */
static int rows(HWND h, wlist *l)
{
    RECT r;
    GetClientRect(h, &r);
    int n = r.bottom / l->ih;
    return n > 0 ? n : 1;
}

/* the items wholly in view from the top one, at least one */
static int page(HWND h, wlist *l)
{
    RECT r;
    GetClientRect(h, &r);
    if (columns(h)) {
        int c = r.right / l->colw;
        return rows(h, l) * (c > 0 ? c : 1);
    }
    if (!own_heights(h))
        return rows(h, l);
    int i = l->top, y = 0;
    while (i < l->n && (y += item_height(h, l, i)) <= r.bottom)
        i++;
    return i > l->top ? i - l->top : 1;
}

/* the furthest top: the last items just fill the list */
static int max_top(HWND h, wlist *l)
{
    int t;
    if (columns(h)) {
        int r = rows(h, l);
        t = (l->n + r - 1) / r * r - page(h, l);
    } else if (own_heights(h)) {
        RECT rc;
        GetClientRect(h, &rc);
        int y = 0;
        for (t = l->n; t > 0 && (y += item_height(h, l, t - 1)) <= rc.bottom; t--)
            ;
        if (t == l->n)                  /* an item taller than the list */
            t--;
    } else {
        t = l->n - page(h, l);
    }
    return t > 0 ? t : 0;
}

static void item_rect(HWND h, wlist *l, int i, RECT *r)
{
    GetClientRect(h, r);
    if (columns(h)) {
        int n = rows(h, l);
        r->left = (i / n - l->top / n) * l->colw;
        r->right = r->left + l->colw;
        r->top = i % n * l->ih;
        r->bottom = r->top + l->ih;
        return;
    }
    int y = 0;
    if (own_heights(h)) {
        for (int k = l->top; k < i; k++)
            y += item_height(h, l, k);
        for (int k = i; k < l->top; k++)
            y -= item_height(h, l, k);
    } else {
        y = (i - l->top) * l->ih;
    }
    r->top = y;
    r->bottom = y + item_height(h, l, i);
}

/* the item at a point of the list; beyond its edge the next one there (a
 * drag scrolls to it); past the last item n */
static int hit(HWND h, wlist *l, int x, int y)
{
    RECT rc;
    GetClientRect(h, &rc);
    int i;
    if (columns(h)) {
        int n = rows(h, l), c = x < 0 ? -1 : (x > rc.right ? rc.right : x) / l->colw;
        int r = y < 0 ? 0 : y / l->ih;
        i = l->top + c * n + (r < n ? r : n - 1);
    } else if (y < 0) {
        i = l->top - 1;
    } else {
        if (y > rc.bottom)
            y = rc.bottom;
        if (own_heights(h)) {
            for (i = l->top; i < l->n && (y -= item_height(h, l, i)) >= 0; i++)
                ;
        } else {
            i = l->top + y / l->ih;
        }
    }
    return i < 0 ? 0 : i > l->n ? l->n : i;
}

/* ---------------------------------------------------------------- scroll bars */

static void set_bar(HWND h, int bar, int max, int pos)
{
    if ((lstyle(h) & LBS_DISABLENOSCROLL) && max <= 0) {
        SetScrollRange(h, bar, 0, 1, FALSE);
        EnableScrollBar(h, bar, ESB_DISABLE_BOTH);
        SetScrollPos(h, bar, 0, TRUE);
        return;
    }
    SetScrollRange(h, bar, 0, max > 0 ? max : 0, FALSE);
    if (lstyle(h) & LBS_DISABLENOSCROLL)
        EnableScrollBar(h, bar, ESB_ENABLE_BOTH);
    if (max > 0)
        SetScrollPos(h, bar, pos, TRUE);
}

/* the top item within its bounds, the scroll bars as the items ask */
static void update_scroll(HWND h, wlist *l)
{
    if (l->in_scroll)                   /* a bar that comes or goes: WM_SIZE */
        return;
    l->in_scroll = 1;
    int col = columns(h);
    for (int pass = 0; pass < 2; pass++) {
        RECT r;
        GetClientRect(h, &r);
        int right = r.right, bottom = r.bottom;
        int maxtop = max_top(h, l);
        if (col)
            l->top -= l->top % rows(h, l);
        if (l->top > maxtop)
            l->top = maxtop;
        if (l->top < 0)
            l->top = 0;
        if (col) {
            if (l->has_hs)
                set_bar(h, SB_HORZ, maxtop / rows(h, l), l->top / rows(h, l));
        } else {
            if (l->has_vs)
                set_bar(h, SB_VERT, maxtop, l->top);
            if (l->has_hs) {
                GetClientRect(h, &r);
                int m = l->hext - r.right;
                if (l->xoff > m)
                    l->xoff = m > 0 ? m : 0;
                set_bar(h, SB_HORZ, m, l->xoff);
            }
        }
        GetClientRect(h, &r);
        if (r.right == right && r.bottom == bottom)
            break;
    }
    l->in_scroll = 0;
}

/* ---------------------------------------------------------------- painting */

static void draw_own(HWND h, HDC dc, wlist *l, int i, const RECT *r, int sel)
{
    DRAWITEMSTRUCT di = { 0 };
    HWND item;
    int id, type;
    HWND p = owner(h, l, &item, &id, &type);
    if (!p)
        return;
    di.CtlType = (UINT)type;
    di.CtlID = (UINT)id;
    di.itemID = (UINT)i;
    di.itemAction = ODA_DRAWENTIRE;
    di.itemState = (sel ? ODS_SELECTED : 0u) | (l->focus && i == l->caret ? ODS_FOCUS : 0u) |
                   (IsWindowEnabled(h) ? 0u : ODS_DISABLED);
    di.hwndItem = item;
    di.hDC = dc;
    di.rcItem = *r;
    di.itemData = l->items[i].data;
    SendMessage(p, WM_DRAWITEM, (WPARAM)id, (LPARAM)(uintptr_t)&di);
}

static void paint_item(HWND h, HDC dc, wlist *l, int i, HBRUSH bg, COLORREF fg, COLORREF bk)
{
    RECT r;
    item_rect(h, l, i, &r);
    int sel = i < l->n && (multisel(h) ? l->items[i].sel : i == l->cur);
    if (own_draw(h) && i < l->n) {      /* its owner draws all of it */
        FillRect(dc, &r, bg);
        SetTextColor(dc, fg);
        SetBkColor(dc, bk);
        draw_own(h, dc, l, i, &r, sel);
        return;
    }
    if (sel) {
        FillRect(dc, &r, user_sys_brush(COLOR_HIGHLIGHT));
        SetTextColor(dc, GetSysColor(COLOR_HIGHLIGHTTEXT));
        SetBkColor(dc, GetSysColor(COLOR_HIGHLIGHT));
    } else {
        FillRect(dc, &r, bg);
        SetTextColor(dc, IsWindowEnabled(h) ? fg : GetSysColor(COLOR_GRAYTEXT));
        SetBkColor(dc, bk);
    }
    if (i < l->n && l->items[i].s) {
        const char *s = l->items[i].s;
        int x = r.left + 2 - l->xoff;
        SetBkMode(dc, TRANSPARENT);
        if (columns(h)) {               /* a long name ends at its column */
            RECT t = r;
            t.left += 2;
            ExtTextOut(dc, x, r.top, ETO_CLIPPED, &t, s, (UINT)lstrlen(s), NULL);
        } else if (lstyle(h) & LBS_USETABSTOPS) {
            TabbedTextOut(dc, x, r.top, s, lstrlen(s), l->ntabs, l->tabs, x);
        } else {
            TextOut(dc, x, r.top, s, lstrlen(s));
        }
    }
    if (l->focus && i == l->caret)
        DrawFocusRect(dc, &r);
}

/* the part of the list in clip */
static void paint_all(HWND h, HDC dc, wlist *l, const RECT *clip)
{
    HBRUSH bg = user_ctl_color(h, dc, CTLCOLOR_LISTBOX);
    COLORREF fg = GetTextColor(dc), bk = GetBkColor(dc);
    SelectObject(dc, user_ctl_font(h));
    RECT rc, r, both;
    GetClientRect(h, &rc);
    int col = columns(h), i;
    for (i = l->top; i < l->n; i++) {
        item_rect(h, l, i, &r);
        if (col ? r.left >= rc.right : r.top >= rc.bottom)
            break;
        if (IntersectRect(&both, &r, clip))
            paint_item(h, dc, l, i, bg, fg, bk);
    }
    if (!l->n) {                        /* an empty one with the focus shows it */
        paint_item(h, dc, l, 0, bg, fg, bk);
        i = 1;
    }
    /* below the last item, at the right of the last column */
    if (col) {
        int n = rows(h, l), c = (i - l->top + n - 1) / n * l->colw;
        if (rc.bottom > n * l->ih) {
            SetRect(&r, 0, n * l->ih, rc.right, rc.bottom);
            FillRect(dc, &r, bg);
        }
        if (i % n) {
            SetRect(&r, c - l->colw, i % n * l->ih, c, n * l->ih);
            FillRect(dc, &r, bg);
        }
        if (c < rc.right) {
            SetRect(&r, c, 0, rc.right, rc.bottom);
            FillRect(dc, &r, bg);
        }
        return;
    }
    item_rect(h, l, i, &r);
    if (r.top < rc.bottom) {
        r.bottom = rc.bottom;
        FillRect(dc, &r, bg);
    }
}

static int shown(HWND h) { return IsWindowVisible(h) && !(lstyle(h) & LBS_NOREDRAW); }

static void redraw(HWND h)
{
    wlist *l = (wlist *)user_ctl_data(h);
    if (!l || !shown(h))
        return;
    HDC dc = GetDC(h);
    RECT rc;
    GetClientRect(h, &rc);
    paint_all(h, dc, l, &rc);
    ReleaseDC(h, dc);
}

/* two items alone (the selection's old place and its new one) */
static void redraw_two(HWND h, wlist *l, int a, int b)
{
    if (!shown(h))
        return;
    HDC dc = GetDC(h);
    HBRUSH bg = user_ctl_color(h, dc, CTLCOLOR_LISTBOX);
    COLORREF fg = GetTextColor(dc), bk = GetBkColor(dc);
    SelectObject(dc, user_ctl_font(h));
    RECT rc, r, both;
    GetClientRect(h, &rc);
    for (int k = 0; k < 2; k++) {
        int i = k ? b : a;
        if (i < l->top || i >= l->n || (k && a == b))
            continue;
        item_rect(h, l, i, &r);
        if (IntersectRect(&both, &r, &rc))
            paint_item(h, dc, l, i, bg, fg, bk);
    }
    ReleaseDC(h, dc);
}

/* the items from i on: drawn when the list is next painted */
static void invalidate_from(HWND h, wlist *l, int i)
{
    RECT rc, r;
    if (!shown(h))
        return;
    GetClientRect(h, &rc);
    if (i > l->top && !columns(h)) {
        item_rect(h, l, i, &r);
        rc.top = r.top;
    }
    if (rc.top < rc.bottom)
        InvalidateRect(h, &rc, FALSE);
}

static int ensure_visible(HWND h, wlist *l, int i)
{
    int old = l->top, p = page(h, l);
    if (i < l->top) {
        l->top = i;
    } else if (i >= l->top + p) {
        if (own_heights(h)) {
            while (l->top < i && i >= l->top + page(h, l))
                l->top++;
        } else if (columns(h)) {
            int r = rows(h, l);
            l->top = (i / r - p / r + 1) * r;
        } else {
            l->top = i - p + 1;
        }
    }
    update_scroll(h, l);
    return l->top != old;
}

/* ---------------------------------------------------------------- the items */

/* where an item goes in a sorted list: after those not greater */
static int sorted_place(HWND h, wlist *l, LPCSTR s)
{
    int lo = 0, hi = l->n;
    while (lo < hi) {
        int mid = (lo + hi) / 2;
        int c = data_items(h) ? compare(h, l, mid, l->items[mid].data, -1, (DWORD)(uintptr_t)s)
                              : lstrcmpi(l->items[mid].s, s ? s : "");
        if (c <= 0)
            lo = mid + 1;
        else
            hi = mid;
    }
    return lo;
}

static int insert(HWND h, wlist *l, int at, LPCSTR s)
{
    if (l->n == l->cap) {
        int nc = l->cap ? l->cap * 2 : 16;
        lbitem *n = (lbitem *)win_realloc(l->items, sizeof(lbitem) * (size_t)nc);
        if (!n) {
            notify(h, LBN_ERRSPACE);
            return LB_ERRSPACE;
        }
        l->items = n;
        l->cap = nc;
    }
    if (at < 0 || at > l->n)
        at = l->n;
    char *copy = data_items(h) ? NULL : win_strdup(s ? s : "");
    if (!data_items(h) && !copy) {
        notify(h, LBN_ERRSPACE);
        return LB_ERRSPACE;
    }
    memmove(&l->items[at + 1], &l->items[at], sizeof(lbitem) * (size_t)(l->n - at));
    l->items[at].s = copy;
    l->items[at].data = data_items(h) ? (DWORD)(uintptr_t)s : 0;
    l->items[at].sel = 0;
    l->items[at].h = 0;
    l->n++;
    if (l->cur >= at) l->cur++;
    if (l->caret >= at && l->n > 1) l->caret++;
    if (l->anchor >= at && l->n > 1) l->anchor++;
    if (own_heights(h))
        l->items[at].h = (uint16_t)measure(h, l, at, l->ih);
    update_scroll(h, l);
    invalidate_from(h, l, at);
    return at;
}

static int valid(wlist *l, WPARAM i) { return l && (int)i >= 0 && (int)i < l->n; }

/* item i begins with (or, whole, is) s, any case; a data item is s */
static int matches(HWND h, wlist *l, int i, LPCSTR s, int whole)
{
    if (data_items(h))
        return lstyle(h) & LBS_SORT
                   ? !compare(h, l, i, l->items[i].data, -1, (DWORD)(uintptr_t)s)
                   : l->items[i].data == (DWORD)(uintptr_t)s;
    const char *t = l->items[i].s;
    if (whole)
        return !lstrcmpi(t, s);
    for (; *s; s++, t++) {
        char a[2] = { *t, 0 }, b[2] = { *s, 0 };
        if (!*t || lstrcmpi(a, b))
            return 0;
    }
    return 1;
}

/* the next item after start that matches, round to it */
static int find(HWND h, wlist *l, int start, LPCSTR s, int whole)
{
    if (!l || !l->n || (!s && !data_items(h)))
        return LB_ERR;
    if (start < -1 || start >= l->n)
        start = -1;
    for (int k = 1; k <= l->n; k++) {
        int i = (start + k + l->n) % l->n;
        if (matches(h, l, i, s, whole))
            return i;
    }
    return LB_ERR;
}

/* ---------------------------------------------------------------- the selection */

static void select_one(HWND h, wlist *l, int i, int notify_change)
{
    if (i < 0 || i >= l->n)
        return;
    int old = l->cur, was = l->caret;
    l->cur = i;
    l->caret = l->anchor = i;
    if (ensure_visible(h, l, i) || (old >= 0 && was != old))
        redraw(h);
    else
        redraw_two(h, l, was, i);
    if (old != i && notify_change)
        notify(h, LBN_SELCHANGE);
}

static void select_range(wlist *l, int a, int b, int on)
{
    if (a > b) { int t = a; a = b; b = t; }
    for (int i = a < 0 ? 0 : a; i <= b && i < l->n; i++)
        l->items[i].sel = on != 0;
}

/* the caret at i: extended, the range from the anchor or (plain) i alone */
static void move_to(HWND h, wlist *l, int i, int shift, int notify_change)
{
    if (i < 0) i = 0;
    if (i >= l->n) i = l->n - 1;
    if (i < 0)
        return;
    if (!multisel(h)) {
        select_one(h, l, i, notify_change);
        return;
    }
    int sel = extended(h) && (shift || !l->add_mode);
    if (sel) {
        select_range(l, 0, l->n - 1, 0);
        if (!shift || l->anchor < 0)
            l->anchor = i;
        select_range(l, l->anchor, i, 1);
    }
    l->caret = i;
    ensure_visible(h, l, i);
    redraw(h);
    if (sel && notify_change)
        notify(h, LBN_SELCHANGE);
}

static void toggle(HWND h, wlist *l, int i)
{
    if (extended(h) && !l->add_mode && !(GetKeyState(VK_CONTROL) & 0x8000))
        select_range(l, 0, l->n - 1, 0), l->items[i].sel = 0;
    l->items[i].sel ^= 1;
    l->caret = l->anchor = i;
    redraw(h);
    notify(h, LBN_SELCHANGE);
}

static void button_down(HWND h, wlist *l, int x, int y, int keys, int twice)
{
    if (GetFocus() != h) {
        SetFocus(h);
        if (user_ctl_data(h) != l)
            return;
    }
    int i = hit(h, l, x, y);
    RECT r;
    if (i < l->n && columns(h)) {       /* below a column's last line: none */
        item_rect(h, l, i, &r);
        if (y >= r.bottom)
            i = l->n;
    }
    if (i >= l->n)
        return;
    if (multisel(h) && !extended(h)) {
        toggle(h, l, i);
    } else {
        l->tracking = 1;
        SetCapture(h);
        SetTimer(h, TRACK_TIMER, 100, NULL);
        if (!extended(h)) {
            select_one(h, l, i, 1);
        } else if ((keys & MK_CONTROL) && !(keys & MK_SHIFT)) {
            l->items[i].sel ^= 1;
            l->drag_sel = l->items[i].sel;
            l->caret = l->anchor = i;
            redraw(h);
            notify(h, LBN_SELCHANGE);
        } else {
            uint8_t add = l->add_mode;
            l->drag_sel = 1;
            l->add_mode = 0;
            move_to(h, l, i, (keys & MK_SHIFT) != 0, 1);
            if (user_ctl_data(h) == l)
                l->add_mode = add;
        }
    }
    if (twice && user_ctl_data(h))
        notify(h, LBN_DBLCLK);
}

static void drag(HWND h, wlist *l, int x, int y)
{
    int i = hit(h, l, x, y);
    if (i >= l->n) i = l->n - 1;
    if (i < 0)
        return;
    if (!extended(h)) {
        if (i != l->cur)
            select_one(h, l, i, 1);
        return;
    }
    if (i == l->caret)
        return;
    select_range(l, l->anchor, l->caret, !l->drag_sel);     /* the drag's own items */
    select_range(l, l->anchor, i, l->drag_sel);
    l->caret = i;
    ensure_visible(h, l, i);
    redraw(h);
    notify(h, LBN_SELCHANGE);
}

static void end_track(HWND h, wlist *l)
{
    if (!l->tracking)
        return;
    l->tracking = 0;
    KillTimer(h, TRACK_TIMER);
    if (GetCapture() == h)
        ReleaseCapture();
}

/* WM_VKEYTOITEM, WM_CHARTOITEM: the owner's answer: 1 the key is done with */
static int owner_key(HWND h, wlist *l, UINT msg, WPARAM wp)
{
    wwnd *w = user_wnd(h);
    if (!(lstyle(h) & LBS_WANTKEYBOARDINPUT) || !w || !w->parent)
        return 0;
    int r = (int16_t)SendMessage(w->parent->h, msg, wp, MAKELPARAM(h, l->caret));
    if (user_ctl_data(h) != l || r == -2)
        return 1;
    if (r < 0)
        return 0;
    move_to(h, l, r, 0, 1);
    return 1;
}

static void scroll_h(HWND h, wlist *l, UINT code, int pos);

static void key_down(HWND h, wlist *l, int vk)
{
    if (owner_key(h, l, WM_VKEYTOITEM, (WPARAM)vk) || !l->n)
        return;
    int i = l->caret < 0 ? 0 : l->caret, p = page(h, l);
    int shift = GetKeyState(VK_SHIFT) < 0;
    if ((vk == VK_LEFT || vk == VK_RIGHT) && !columns(h)) {
        if (l->has_hs && l->hext) {
            scroll_h(h, l, vk == VK_LEFT ? SB_LINEUP : SB_LINEDOWN, 0);
            return;
        }
        vk = vk == VK_LEFT ? VK_UP : VK_DOWN;
    }
    switch (vk) {
    case VK_UP: i--; break;
    case VK_DOWN: i++; break;
    case VK_LEFT: i -= i >= rows(h, l) ? rows(h, l) : 0; break;
    case VK_RIGHT: i += i + rows(h, l) < l->n ? rows(h, l) : 0; break;
    case VK_PRIOR: i -= p > 1 ? p - 1 : 1; break;
    case VK_NEXT: i += p > 1 ? p - 1 : 1; break;
    case VK_HOME: i = 0; break;
    case VK_END: i = l->n - 1; break;
    case VK_SPACE:
        if (multisel(h))
            toggle(h, l, i);
        return;
    case VK_F8:
        if (extended(h) && shift)
            l->add_mode ^= 1;
        return;
    default:
        return;
    }
    move_to(h, l, i, shift, 1);
}

/* ---------------------------------------------------------------- scrolling */

static void set_top(HWND h, wlist *l, int t)
{
    int old = l->top;
    l->top = t < 0 ? 0 : t;
    update_scroll(h, l);
    if (l->top != old)
        redraw(h);
}

static void scroll_v(HWND h, wlist *l, UINT code, int pos)
{
    int p = page(h, l), t = l->top;
    if (columns(h))
        return;
    switch (code) {
    case SB_LINEUP: t--; break;
    case SB_LINEDOWN: t++; break;
    case SB_PAGEUP: t -= p > 1 ? p - 1 : 1; break;
    case SB_PAGEDOWN: t += p > 1 ? p - 1 : 1; break;
    case SB_THUMBTRACK: case SB_THUMBPOSITION: t = pos; break;
    case SB_TOP: t = 0; break;
    case SB_BOTTOM: t = l->n; break;
    default: return;
    }
    set_top(h, l, t);
}

static void scroll_h(HWND h, wlist *l, UINT code, int pos)
{
    RECT rc;
    GetClientRect(h, &rc);
    int col = columns(h), r = rows(h, l);
    int at = col ? l->top / r : l->xoff;
    int line = col ? 1 : l->colw / 15, whole = col ? page(h, l) / r : rc.right;
    int max = col ? max_top(h, l) / r : l->hext - rc.right;
    switch (code) {
    case SB_LINEUP: at -= line; break;
    case SB_LINEDOWN: at += line; break;
    case SB_PAGEUP: at -= whole; break;
    case SB_PAGEDOWN: at += whole; break;
    case SB_THUMBTRACK: case SB_THUMBPOSITION: at = pos; break;
    case SB_TOP: at = 0; break;
    case SB_BOTTOM: at = max; break;
    default: return;
    }
    if (at > max) at = max;
    if (at < 0) at = 0;
    if (col) {
        set_top(h, l, at * r);
    } else if (at != l->xoff) {
        l->xoff = at;
        update_scroll(h, l);
        redraw(h);
    }
}

/* ---------------------------------------------------------------- tabs, the font */

static int char_width(HWND h)
{
    HDC dc = GetDC(h);
    TEXTMETRIC tm;
    HGDIOBJ old = SelectObject(dc, user_ctl_font(h));
    GetTextMetrics(dc, &tm);
    SelectObject(dc, old);
    ReleaseDC(h, dc);
    return tm.tmAveCharWidth > 0 ? tm.tmAveCharWidth : 8;
}

/* n tab stops in dialog units (quarters of a character) */
static int set_tabs(HWND h, wlist *l, int n, const void *units)
{
    int w = char_width(h), none = 2;
    if (!(lstyle(h) & LBS_USETABSTOPS))
        return FALSE;
    if (!n || !units) {
        n = 1;
        units = &none;
    }
    int *t = (int *)win_realloc(l->tabs, sizeof(int) * (size_t)n);
    if (!t)
        return FALSE;
    l->tabs = t;
    l->ntabs = n;
    memcpy(t, units, sizeof(int) * (size_t)n);
    for (int i = 0; i < n; i++)
        t[i] = t[i] * w / 4 > 0 ? t[i] * w / 4 : 1;
    return TRUE;
}

/* the text of item i of a list, "" if it has none (combo boxes) */
const char *user_list_text(HWND h, int i)
{
    wlist *l = (wlist *)user_ctl_data(h);
    return valid(l, (WPARAM)i) && l->items[i].s ? l->items[i].s : "";
}

/* ---------------------------------------------------------------- window procedure */

static LRESULT list_message(HWND h, wlist *l, UINT msg, WPARAM wp, LPARAM lp);

/* a list as tall as the items it shows whole (LBS_NOINTEGRALHEIGHT: as it
 * is); 1 if it is made less tall, its WM_SIZE sent */
static int whole_items(HWND h, wlist *l)
{
    RECT r, w;
    if ((lstyle(h) & (LBS_NOINTEGRALHEIGHT | LBS_OWNERDRAWVARIABLE)) || l->in_scroll || l->ih < 1)
        return 0;
    GetClientRect(h, &r);
    int rest = r.bottom > l->ih ? r.bottom % l->ih : 0;
    if (!rest)
        return 0;
    GetWindowRect(h, &w);
    SetWindowPos(h, 0, 0, 0, w.right - w.left, w.bottom - w.top - rest,
                 SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    return 1;
}

LRESULT CALLBACK user_listbox_proc(HWND h, UINT msg, WPARAM wp, LPARAM lp)
{
    wlist *l = (wlist *)user_ctl_data(h);
    if (msg == WM_CREATE) {
        l = (wlist *)win_alloc(sizeof(*l));
        if (!l)
            return -1;
        user_ctl_set_data(h, l);
        l->combo = user_list_combo;
        user_list_combo = 0;
        l->cur = -1;
        l->ih = 16;
        l->colw = 15 * char_width(h);
        l->has_vs = (lstyle(h) & WS_VSCROLL) != 0;
        l->has_hs = (lstyle(h) & WS_HSCROLL) != 0;
        if (lstyle(h) & LBS_USETABSTOPS) {
            int every = 32;
            set_tabs(h, l, 1, &every);
        }
        measure_fixed(h, l);
        update_scroll(h, l);
        return 0;
    }
    if (l && msg > WM_USER && msg <= LB_ITEMFROMPOINT)
        return list_message(h, l, msg, wp, lp);
    if (l) switch (msg) {
    case WM_NCDESTROY:
        for (int i = 0; i < l->n; i++)
            win_free(l->items[i].s);
        win_free(l->items);
        win_free(l->tabs);
        win_free(l);
        user_ctl_set_data(h, NULL);
        RemoveProp(h, MAKEINTATOM(1));
        return 0;
    case WM_DESTROY:
        end_track(h, l);
        for (int i = l->n - 1; i >= 0 && own_draw(h); i--)
            item_gone(h, l, i);
        break;
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(h, &ps);
        paint_all(h, dc, l, &ps.rcPaint);
        EndPaint(h, &ps);
        return 0;
    }
    case WM_SIZE: {
        int top = l->top;
        if (whole_items(h, l))
            return 0;
        update_scroll(h, l);
        if (l->top != top || columns(h))
            InvalidateRect(h, NULL, FALSE);
        return 0;
    }
    case WM_SETFONT:                    /* its lines the font's height */
        SetProp(h, MAKEINTATOM(1), (HANDLE)wp);
        l->ih = user_ctl_line(h);
        measure_fixed(h, l);
        if (!whole_items(h, l))
            update_scroll(h, l);
        if (lp)
            InvalidateRect(h, NULL, TRUE);
        return 0;
    case WM_GETFONT:
        return GetProp(h, MAKEINTATOM(1));
    case WM_SETREDRAW: {
        wwnd *w = user_wnd(h);
        if (wp) w->style &= ~(DWORD)LBS_NOREDRAW; else w->style |= LBS_NOREDRAW;
        if (wp) InvalidateRect(h, NULL, TRUE);
        return 0;
    }
    case WM_GETDLGCODE:
        return DLGC_WANTARROWS | DLGC_WANTCHARS;
    case WM_SETFOCUS:
        l->focus = 1;
        if (l->caret < 0) l->caret = 0;
        redraw(h);
        notify(h, LBN_SETFOCUS);
        return 0;
    case WM_KILLFOCUS:
        end_track(h, l);
        l->focus = 0;
        l->add_mode = 0;
        redraw(h);
        notify(h, LBN_KILLFOCUS);
        return 0;
    case WM_CANCELMODE:
        end_track(h, l);
        break;
    case WM_ENABLE:
        InvalidateRect(h, NULL, TRUE);
        return 0;
    case WM_LBUTTONDOWN:
    case WM_LBUTTONDBLCLK:
        button_down(h, l, (int16_t)LOWORD(lp), (int16_t)HIWORD(lp), (int)wp,
                    msg == WM_LBUTTONDBLCLK);
        return 0;
    case WM_MOUSEMOVE:
        if (l->tracking) {              /* beyond an edge the timer scrolls */
            RECT rc;
            POINT p = { (int16_t)LOWORD(lp), (int16_t)HIWORD(lp) };
            GetClientRect(h, &rc);
            if (PtInRect(&rc, p))
                drag(h, l, p.x, p.y);
        }
        return 0;
    case WM_TIMER:
        if (wp == TRACK_TIMER && l->tracking) {
            POINT p;
            GetCursorPos(&p);
            ScreenToClient(h, &p);
            drag(h, l, p.x, p.y);
            return 0;
        }
        break;
    case WM_LBUTTONUP:
        if (l->tracking)
            drag(h, l, (int16_t)LOWORD(lp), (int16_t)HIWORD(lp));
        if (user_ctl_data(h) == l)
            end_track(h, l);
        return 0;
    case WM_KEYDOWN:
        key_down(h, l, (int)wp);
        return 0;
    case WM_CHAR: {
        if (wp < 32)
            return 0;
        if (data_items(h)) {
            owner_key(h, l, WM_CHARTOITEM, wp);
            return 0;
        }
        if (wp == ' ' && multisel(h))
            return 0;
        char s[2] = { (char)wp, 0 };
        int i = find(h, l, l->caret < 0 ? 0 : l->caret, s, 0);
        if (i >= 0)
            move_to(h, l, i, 0, 1);
        return 0;
    }
    case WM_VSCROLL:
        scroll_v(h, l, (UINT)wp, (int16_t)LOWORD(lp));
        return 0;
    case WM_HSCROLL:
        scroll_h(h, l, (UINT)wp, (int16_t)LOWORD(lp));
        return 0;
    }
    return DefWindowProc(h, msg, wp, lp);
}

static void reset(HWND h, wlist *l)
{
    for (int i = l->n - 1; i >= 0; i--) {
        item_gone(h, l, i);
        win_free(l->items[i].s);
        l->items[i].s = NULL;
    }
    l->n = 0;
    l->cur = -1;
    l->caret = l->anchor = 0;
    l->top = 0;
    l->xoff = 0;
    update_scroll(h, l);
    if (shown(h))
        InvalidateRect(h, NULL, TRUE);
}

static LRESULT list_message(HWND h, wlist *l, UINT msg, WPARAM wp, LPARAM lp)
{
    LPCSTR s = (LPCSTR)(intptr_t)lp;
    int at = (int16_t)wp;
    switch (msg) {
    case LB_ADDSTRING:
        return insert(h, l, lstyle(h) & LBS_SORT ? sorted_place(h, l, s) : l->n, s);
    case LB_INSERTSTRING:
        return insert(h, l, at, s);
    case LB_DELETESTRING: {
        if (!valid(l, wp))
            return LB_ERR;
        item_gone(h, l, at);
        win_free(l->items[at].s);
        memmove(&l->items[at], &l->items[at + 1], sizeof(lbitem) * (size_t)(l->n - at - 1));
        l->n--;
        if (l->cur == at) l->cur = -1;
        else if (l->cur > at) l->cur--;
        if (l->caret > at || l->caret >= l->n) l->caret = l->caret > 0 ? l->caret - 1 : 0;
        if (l->anchor > at || l->anchor >= l->n) l->anchor = l->anchor > 0 ? l->anchor - 1 : 0;
        int top = l->top;
        update_scroll(h, l);
        invalidate_from(h, l, l->top == top ? at : l->top);
        return l->n;
    }
    case LB_RESETCONTENT:
        reset(h, l);
        return 0;
    case LB_SETCURSEL: {
        if (multisel(h))
            return LB_ERR;
        if (at == -1 && l->cur >= 0) {
            int old = l->cur;
            l->cur = -1;
            redraw_two(h, l, old, old);
        }
        if (!valid(l, wp))
            return LB_ERR;
        select_one(h, l, at, 0);
        return at;
    }
    case LB_GETCURSEL:
        return multisel(h) ? l->caret : l->cur;
    case LB_GETTEXT:
        if (!valid(l, wp))
            return LB_ERR;
        if (data_items(h)) {
            memcpy((void *)(intptr_t)lp, &l->items[at].data, sizeof(DWORD));
            return sizeof(DWORD);
        }
        lstrcpy((LPSTR)(intptr_t)lp, l->items[at].s);
        return lstrlen(l->items[at].s);
    case LB_GETTEXTLEN:
        return !valid(l, wp) ? LB_ERR : data_items(h) ? (int)sizeof(DWORD) : lstrlen(l->items[at].s);
    case LB_GETCOUNT:
        return l->n;
    case LB_SELECTSTRING: {
        int i = multisel(h) ? LB_ERR : find(h, l, at, s, 0);
        if (i >= 0)
            select_one(h, l, i, 0);
        return i;
    }
    case LB_FINDSTRING:
    case LB_FINDSTRINGEXACT:
        return find(h, l, at, s, msg == LB_FINDSTRINGEXACT);
    case LB_DIR:
        return s ? user_dir_fill(h, LB_ADDSTRING, s, (UINT)wp) : LB_ERR;
    case LB_ADDFILE:
        return s ? user_dir_fill(h, LB_ADDSTRING, s, 0) : LB_ERR;
    case LB_SETTOPINDEX:
        if (!valid(l, wp) && wp)
            return LB_ERR;
        set_top(h, l, at);
        return 0;
    case LB_GETTOPINDEX:
        return l->top;
    case LB_GETITEMDATA:
        return valid(l, wp) ? (LRESULT)l->items[at].data : LB_ERR;
    case LB_SETITEMDATA:
        if (!valid(l, wp))
            return LB_ERR;
        l->items[at].data = (DWORD)lp;
        return 0;
    case LB_SETSEL: {
        int i = (int16_t)LOWORD(lp);
        if (!multisel(h) || i < -1 || i >= l->n)
            return LB_ERR;
        if (i < 0) {
            select_range(l, 0, l->n - 1, wp != 0);
        } else {
            l->items[i].sel = wp != 0;
            if (wp) {
                l->caret = l->anchor = i;
                ensure_visible(h, l, i);
            }
        }
        redraw(h);
        return 0;
    }
    case LB_SELITEMRANGE:               /* first, last in lParam */
    case LB_SELITEMRANGEEX: {           /* Win32's: first, last; the other way round none */
        int a = msg == LB_SELITEMRANGE ? LOWORD(lp) : (int)wp;
        int b = msg == LB_SELITEMRANGE ? HIWORD(lp) : (int)lp;
        if (!multisel(h))
            return LB_ERR;
        select_range(l, a, b, msg == LB_SELITEMRANGE ? wp != 0 : a <= b);
        redraw(h);
        return 0;
    }
    case LB_GETSEL:
        return !valid(l, wp) ? LB_ERR : multisel(h) ? l->items[at].sel : at == l->cur;
    case LB_GETSELCOUNT:
    case LB_GETSELITEMS: {              /* their numbers, wParam of them at most */
        if (!multisel(h))
            return LB_ERR;
        int c = 0;
        for (int k = 0; k < l->n; k++)
            if (l->items[k].sel) {
                if (msg == LB_GETSELITEMS) {
                    if (c >= (int)wp)
                        break;
                    memcpy((char *)(intptr_t)lp + (size_t)c * sizeof(int), &k, sizeof(int));
                }
                c++;
            }
        return c;
    }
    case LB_GETITEMRECT: {
        if (!valid(l, wp) && wp)
            return LB_ERR;
        RECT r;
        item_rect(h, l, at, &r);
        memcpy((void *)(intptr_t)lp, &r, sizeof(r));
        return 0;
    }
    case LB_SETTABSTOPS:
        return set_tabs(h, l, at, (const void *)(intptr_t)lp);
    case LB_GETHORIZONTALEXTENT:
        return l->hext;
    case LB_SETHORIZONTALEXTENT:
        l->hext = at;
        update_scroll(h, l);
        return 0;
    case LB_SETCOLUMNWIDTH:
        if (columns(h) && at > 0) {
            l->colw = at;
            update_scroll(h, l);
            InvalidateRect(h, NULL, TRUE);
        }
        return 0;
    case LB_SETANCHORINDEX:
        l->anchor = at < l->n ? at : l->n - 1;
        return 0;
    case LB_GETANCHORINDEX:
        return l->anchor;
    case LB_SETCARETINDEX: {
        if (!valid(l, wp))
            return LB_ERR;
        int old = l->caret;
        l->caret = at;
        if (ensure_visible(h, l, at))
            redraw(h);
        else
            redraw_two(h, l, old, at);
        return 0;
    }
    case LB_GETCARETINDEX:
        return l->caret;
    case LB_SETITEMHEIGHT:
        if (LOWORD(lp) < 1 || LOWORD(lp) > 0x7fff || (own_heights(h) && !valid(l, wp)))
            return LB_ERR;
        if (own_heights(h))
            l->items[at].h = LOWORD(lp);
        else
            l->ih = LOWORD(lp);
        if (!whole_items(h, l))
            update_scroll(h, l);
        InvalidateRect(h, NULL, TRUE);
        return 0;
    case LB_GETITEMHEIGHT:
        return own_heights(h) && !valid(l, wp) ? LB_ERR : item_height(h, l, at);
    case LB_ITEMFROMPOINT: {            /* Windows 95's: the nearest, 1 outside */
        RECT rc;
        POINT p = { (int16_t)LOWORD(lp), (int16_t)HIWORD(lp) };
        GetClientRect(h, &rc);
        int i = hit(h, l, p.x, p.y), out = !PtInRect(&rc, p) || i >= l->n;
        return MAKELONG(i < l->n ? i : l->n - 1, out);
    }
    }
    return DefWindowProc(h, msg, wp, lp);
}
