/*
 * winweb.h - WINWEB.EXE, the graphical web browser: what its files share.
 *
 *   winweb.c   the windows, the network, the pages visited
 *   page.c     a page: from HTML to a tree of elements; forms
 *   style.c    the style sheets: how each element looks
 *   layout.c   from the tree to places on the screen; drawing, links, finding
 *   script.c   JavaScript: what a page's scripts see of it
 *   picture.c  GIF, PNG and JPEG
 *   text.c     letters: Unicode and Windows-1251
 *   pool.c     the memory of a page
 *
 * HTTP, inflate and the reader of tags are the firmware's (dos_net.h), and so
 * is the engine for JavaScript (dos_js.h).
 *
 * Copyright (c) 2026 murm386 contributors. MIT License.
 */
#ifndef WINWEB_H
#define WINWEB_H
#include <stdint.h>
#include <stdbool.h>
#include "windows.h"
#include "dos_net.h"

extern const dos_net_api *net;

/* A long piece of work calls it now and then: the messages are served, and
 * not 0 says to give up */
extern int (*work_goes_on)(void);

/* -------------------------------------------------------------- pictures */

enum { PIC_WAITS, PIC_GOOD, PIC_BAD };

typedef struct picture {
    struct picture *next;
    char *url;
    uint8_t state;
    int w, h;                   /* its own size, 0 not known yet */
    int want_w, want_h;         /* the page's, 0 none: larger pictures are made smaller */
    int most_w;                 /* the window has no room for more, 0 any */
    COLORREF under;             /* behind what is transparent */
    int bits_w, bits_h;
    uint8_t *bits;              /* 8 bits a pixel, from the last row to the first */
    uint32_t used;              /* when a page has last had it */
} picture;

/* The colours of the display; again when it has another palette */
void colours_make(HDC dc);
HPALETTE colours_palette(void);         /* 0: the display has none */
/* data: the whole file. False: it is damaged, of another kind or too large. */
bool picture_read(picture *p, const uint8_t *data, uint32_t len);
void picture_draw(HDC dc, const picture *p, int x, int y, int w, int h);
uint32_t picture_bytes(const picture *p);

/* ---------------------------------------------------------------- a page */

enum { FONT_SMALL, FONT_MEDIUM, FONT_LARGE };

typedef struct page page;
typedef struct node node;

/* What is under the mouse */
typedef struct target {
    node *at;                   /* the innermost element there */
    node *link;                 /* <a>, or NULL */
    node *image;
    node *field;
    RECT rect;                  /* of the field, in the page */
} target;

enum {
    FIELD_TEXT, FIELD_PASSWORD, FIELD_AREA, FIELD_CHECK, FIELD_RADIO, FIELD_SELECT,
    FIELD_SUBMIT, FIELD_RESET, FIELD_IMAGE, FIELD_BUTTON, FIELD_HIDDEN, FIELD_OPTION
};

typedef struct option {
    struct option *next;
    char *text;
    struct field *f;            /* f->on: it is chosen */
} option;

typedef struct field {
    node *n;
    uint8_t type;
    bool on;                    /* check boxes, radio buttons, options */
    bool touched;               /* `on` is not what the attribute says */
    bool many;                  /* <select multiple> */
    uint16_t cols, rows;
    int limit;                  /* characters */
    char *value;                /* or NULL: as in the page */
    char *initial;
    option *options;
    uint32_t options_of;        /* the state of the page they are of */
} field;

/* Style sheets and scripts that have a file of their own */
typedef struct sheet {
    struct sheet *next;
    node *n;                    /* <style>, <link>; NULL: that of the browser */
    struct sheet *of;           /* the one that has it as @import */
    char *url;                  /* it is still to come; relative to `of` or the page */
    char *full;                 /* where it has come from */
    char *media;                /* when it counts, or NULL */
    uint8_t state;              /* SHEET_* */
    /* style.c's */
    struct piece *memory;
    struct rule *rules, *last_rule;
    struct media *all_media;
    uint32_t order;
} sheet;

enum { SHEET_WAITS, SHEET_READY, SHEET_FAILED };

void page_fonts(int size);              /* FONT_*: for the pages laid out from now on */
void page_fonts_free(void);
HFONT page_font(HDC dc, const page *p, const node *n, int *height);     /* that a node has */

/* charset: DOS_NET_*, -1 not known. html: else it is plain text. NULL: no memory. */
page *page_new(int charset, bool html, bool styles, bool scripts);
void page_free(page *p);
void page_data(page *p, const void *data, uint32_t len);
void page_end(page *p);
bool page_changed(const page *p);       /* since it was laid out */
void page_layout(page *p, HDC dc, int width, int height);       /* those of the window */

const char *page_title(page *p);        /* or "" */
const char *page_base(const page *p);   /* <base>, or NULL */
const char *page_refresh(const page *p, int *seconds);
int page_charset(const page *p);
COLORREF page_back(const page *p);
int page_width(const page *p);          /* as laid out */
int page_height(const page *p);
bool page_full(const page *p);          /* there was not enough memory for all of it */
uint32_t page_bytes(const page *p);

/* The text at y, and where it is after the page has been laid out again */
const char *page_mark(const page *p, int y, int *below);
int page_marked(const page *p, const char *mark);       /* its y, or -1 */

/* The part of it that `clip` shows, with the point x, y at the corner */
void page_draw(page *p, HDC dc, const RECT *clip, int x, int y);
bool page_at(page *p, int x, int y, target *t);
int page_anchor(page *p, const char *name);     /* its y, or -1 */
/* The next link or field after the focus (dir 1), or before it (-1). from: y
 * where to begin without a focus. False: there is none. */
bool page_focus(page *p, int dir, int from, target *t);
node *page_focused(const page *p, target *t);
void page_focus_on(page *p, node *n);    /* a link or a field; NULL: none */
/* The field that the user is filling in: NULL then, if it goes */
void page_edit(page *p, node *n);
node *page_edited(const page *p);
/* The next place of a text after the last one found, or from y; its rectangle.
 * It is shown inverted. */
bool page_find(page *p, const char *text, bool same_case, bool again, int y, RECT *place);
char *page_text(page *p);               /* all of it, malloc */
bool node_place(page *p, const node *n, RECT *r);       /* false: it is not shown */
bool node_hand(const page *p, const node *n);           /* the page wants a hand on it */

/* What a click on n is for: a link, a field, a button, <summary>, or NULL */
node *node_active(page *p, node *n);
bool node_toggle(page *p, node *n);     /* <summary>: open, or closed again */

const char *link_address(const node *link);
const char *image_address(const node *image);
field *node_field(node *n);
/* The pictures of the page, one by one; `picture` is what image_set() has given */
node *page_images(page *p, node *after);
bool page_images_new(page *p);          /* since it was called the last time */
picture *image_picture(const node *image);
void image_set(page *p, node *image, picture *pic);
void image_size(page *p, const node *image, int *w, int *h);    /* asked for, 0 none */
COLORREF image_under(page *p, const node *image);
void image_ready(page *p, const node *image);   /* its picture has come */
int image_y(const node *image);

/* Those that are to come from the network: the first one, or NULL */
sheet *page_sheet(page *p);
/* text: UTF-8 or as the server says; NULL: it has not come */
void sheet_ready(page *p, sheet *s, const char *text, uint32_t len, const char *from);

const char *field_text(const field *f);
const char *field_area(page *p, field *f);      /* the same, for <textarea>, too */
void field_set(page *p, field *f, const char *text);
void field_click(page *p, field *f);            /* a check box or a radio button */
bool field_off(const field *f);                 /* disabled */
option *field_options(page *p, field *f);
void field_choose(page *p, field *f, int i, bool on);   /* the option i */
node *field_form(page *p, const node *n);       /* or NULL */
void form_reset(page *p, node *form);
/* The data of a form: malloc, or NULL. by: the button, or NULL. */
char *form_data(page *p, node *form, const field *by);
const char *form_action(const node *form);      /* "": the page itself */
bool form_posts(const node *form);
/* The button that Enter in a field presses, or NULL */
node *form_button(page *p, node *form);

/* ------------------------------------------------------------------ text */

/* A character in Windows-1251: up to 4 for those it does not have, 0 for the
 * invisible ones */
int to_ansi(uint32_t c, char out[4]);
uint32_t to_utf8(char *to, uint32_t size, const char *ansi);    /* its length */
uint32_t from_ansi(char c);
bool same_text(const char *a, const char *b);           /* case ignored */
uint32_t until(const char *t, const char *set);         /* characters before one of the set */
const char *find_text(const char *text, const char *what);      /* case ignored */
#endif
