/*
 * frank-dev — Turbo Pascal's Graph unit (the BGI) for p2c's C: VGA's 640x480
 * in 16 colours (VGAHi), drawn on fk's 640x480 picture of 8 bits a pixel
 * (a byte the colour's number, the palette the colours). The viewport, line
 * styles, fill patterns and flood fill, polygons, arcs and pies, text in the
 * PC's 8x8 font (all 256 characters: VileR's IBM BIOS, CC BY-SA 4.0, as the
 * BGI's DefaultFont took it from the ROM) and the BGI's stroked fonts (Triplex,
 * Small, Sans Serif, Gothic and TP 7's six more: third_party/bgifonts, read
 * from /frankdev/lang/pascal/bgi when asked for, as the BGI read its .CHR
 * files) at any size and both directions, GetImage/PutImage, the palette.
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <stdbool.h>
#include <stdint.h>

#include <p2c/p2c.h>
#include <fk.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define GRAPH_G
#include "graph.h"

#include "../../../third_party/oldschool-pc-fonts/ibm_bios_8x8.h"

#define W 640
#define H 480

static uint8_t *fb;
static int pitch;
static short result = grOk;              /* (DetectGraph before InitGraph reads it) */
static int color = 15, bkcolor;
static int cpx, cpy;                         /* the current position, viewport-relative */
static int vx1, vy1, vx2 = W - 1, vy2 = H - 1, vclip = 1;
static int lstyle, lpattern = 0xFFFF, lthick = 1;
static int fpattern = SolidFill, fcolor = 15;
static uint8_t userfill[8] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
static int tfont, tdir, tsize = 1, thoriz, tvert = TopText, tmx = 1, tdx = 1, tmy = 1, tdy = 1;
static int wmode;
static int pal[16];                           /* EGA colour numbers (0..63) */
static ArcCoordsType arc;

static const uint8_t fills[12][8] = {
    {0, 0, 0, 0, 0, 0, 0, 0},                                   /* EmptyFill */
    {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF},           /* SolidFill */
    {0xFF, 0xFF, 0, 0, 0xFF, 0xFF, 0, 0},                       /* LineFill */
    {0x01, 0x02, 0x04, 0x08, 0x10, 0x20, 0x40, 0x80},           /* LtSlashFill */
    {0xE0, 0xC1, 0x83, 0x07, 0x0E, 0x1C, 0x38, 0x70},           /* SlashFill */
    {0xF0, 0x78, 0x3C, 0x1E, 0x0F, 0x87, 0xC3, 0xE1},           /* BkSlashFill */
    {0xA5, 0xD2, 0x69, 0xB4, 0x5A, 0x2D, 0x96, 0x4B},           /* LtBkSlashFill */
    {0xFF, 0x88, 0x88, 0x88, 0xFF, 0x88, 0x88, 0x88},           /* HatchFill */
    {0x81, 0x42, 0x24, 0x18, 0x18, 0x24, 0x42, 0x81},           /* XHatchFill */
    {0xCC, 0x33, 0xCC, 0x33, 0xCC, 0x33, 0xCC, 0x33},           /* InterleaveFill */
    {0x80, 0x00, 0x08, 0x00, 0x80, 0x00, 0x08, 0x00},           /* WideDotFill */
    {0x88, 0x00, 0x22, 0x00, 0x88, 0x00, 0x22, 0x00},           /* CloseDotFill */
};
static const int line_patterns[4] = {0xFFFF, 0xCCCC, 0xF8E7, 0xF8F8};   /* Solid, Dotted, Center, Dashed */

/* an EGA colour number (rgbRGB bits) as 0xRRGGBB */
static unsigned ega_rgb(int c) {
    const int r = ((c >> 2) & 1) * 2 + ((c >> 5) & 1), g = ((c >> 1) & 1) * 2 + ((c >> 4) & 1),
              b = (c & 1) * 2 + ((c >> 3) & 1);
    return (unsigned)(r * 85) << 16 | (unsigned)(g * 85) << 8 | (unsigned)(b * 85);
}
static const int ega_default[16] = {0, 1, 2, 3, 4, 5, 20, 7, 56, 57, 58, 59, 60, 61, 62, 63};

/* ---- pixels ---- */

static inline void put(int x, int y, int c) {
    x += vx1, y += vy1;
    if (vclip && (x < vx1 || x > vx2 || y < vy1 || y > vy2)) return;
    if ((unsigned)x >= W || (unsigned)y >= H || !fb) return;
    uint8_t *p = fb + y * pitch + x;
    *p = wmode == XORPut ? (uint8_t)((*p ^ c) & 15) : (uint8_t)(c & 15);
}

static inline int get(int x, int y) {
    x += vx1, y += vy1;
    if ((unsigned)x >= W || (unsigned)y >= H || !fb) return 0;
    return fb[y * pitch + x];
}

/* a filled span, viewport-relative, in the fill pattern */
static void span(int xa, int xb, int y) {
    if (xa > xb) {
        const int t = xa;
        xa = xb, xb = t;
    }
    const uint8_t *pat = fpattern == UserFill ? userfill : fills[fpattern < 12 ? fpattern : 1];
    const uint8_t row = pat[(y + vy1) & 7];
    for (int x = xa; x <= xb; x++) {
        const int on = row & (0x80 >> ((x + vx1) & 7));
        put(x, y, on ? fcolor : bkcolor);
    }
}

/* ---- lines ---- */

static int pat_bit;
static void line1(int x0, int y0, int x1, int y1) {
    int dx = abs(x1 - x0), sx = x0 < x1 ? 1 : -1, dy = -abs(y1 - y0), sy = y0 < y1 ? 1 : -1, e = dx + dy;
    for (;;) {
        if (lpattern & (0x8000 >> (pat_bit++ & 15))) put(x0, y0, color);
        if (x0 == x1 && y0 == y1) break;
        const int e2 = 2 * e;
        if (e2 >= dy) e += dy, x0 += sx;
        if (e2 <= dx) e += dx, y0 += sy;
    }
}

static void line(int x0, int y0, int x1, int y1) {
    pat_bit = 0;
    line1(x0, y0, x1, y1);
    if (lthick >= 3) {
        if (abs(x1 - x0) > abs(y1 - y0)) {
            pat_bit = 0, line1(x0, y0 - 1, x1, y1 - 1);
            pat_bit = 0, line1(x0, y0 + 1, x1, y1 + 1);
        } else {
            pat_bit = 0, line1(x0 - 1, y0, x1 - 1, y1);
            pat_bit = 0, line1(x0 + 1, y0, x1 + 1, y1);
        }
    }
}

/* ---- polygons: the scanline fill ---- */

static void fill_poly(int n, const short *pts) {
    if (n < 3) return;
    int ymin = pts[1], ymax = pts[1];
    for (int i = 1; i < n; i++) {
        if (pts[2 * i + 1] < ymin) ymin = pts[2 * i + 1];
        if (pts[2 * i + 1] > ymax) ymax = pts[2 * i + 1];
    }
    int xs[64];
    for (int y = ymin; y <= ymax; y++) {
        int k = 0;
        for (int i = 0; i < n && k < 64; i++) {
            const int x0 = pts[2 * i], y0 = pts[2 * i + 1];
            const int x1 = pts[2 * ((i + 1) % n)], y1 = pts[2 * ((i + 1) % n) + 1];
            if ((y0 <= y && y1 > y) || (y1 <= y && y0 > y)) xs[k++] = x0 + (y - y0) * (x1 - x0) / (y1 - y0);
        }
        for (int i = 1; i < k; i++)
            for (int j = i; j > 0 && xs[j - 1] > xs[j]; j--) {
                const int t = xs[j];
                xs[j] = xs[j - 1], xs[j - 1] = t;
            }
        for (int i = 0; i + 1 < k; i += 2) span(xs[i], xs[i + 1], y);
    }
}

/* ---- the unit ---- */

Void InitGraph(short *GraphDriver, short *GraphMode, Char *PathToDriver) {
    (void)PathToDriver;
    if (*GraphDriver != Detect && *GraphDriver != VGA && *GraphDriver != EGA) {
        result = grInvalidDriver;
        return;
    }
    *GraphDriver = VGA, *GraphMode = VGAHi;
    fflush(stdout);
    fb = fk_gfx_open(W, H, 8);
    if (!fb) {
        result = grNoLoadMem;
        return;
    }
    fk_gfx_info_t gi;
    fk_gfx_info(&gi);
    pitch = gi.pitch;
    result = grOk;
    GraphDefaults();
    ClearDevice();
}

Void DetectGraph(short *GraphDriver, short *GraphMode) {
    *GraphDriver = VGA, *GraphMode = VGAHi;
    result = grOk;
}

Void CloseGraph(void) {
    if (fb) fk_gfx_close();
    fb = NULL;
}

Void RestoreCrtMode(void) { CloseGraph(); }

Void SetGraphMode(int Mode) {
    short d = VGA, m = (short)Mode;
    if (!fb) InitGraph(&d, &m, "");
    else ClearDevice();
}

short GetGraphMode(void) { return VGAHi; }
unsigned short GetMaxMode(void) { return VGAHi; }
Void GetModeRange(int GraphDriver, short *LoMode, short *HiMode) {
    (void)GraphDriver;
    *LoMode = VGALo, *HiMode = VGAHi;
}
Char *GetDriverName(Char *Result) { return strcpy(Result, "VGA"); }
Char *GetModeName(Char *Result, int ModeNumber) {
    (void)ModeNumber;
    return strcpy(Result, "640 x 480 VGA");
}

short GraphResult(void) {
    const short r = result;
    result = grOk;
    return r;
}

Char *GraphErrorMsg(Char *Result, int ErrorCode) {
    static const char *const m[] = {"No error", "(BGI) graphics not installed", "Graphics hardware not detected",
                                    "Device driver file not found", "Invalid device driver file",
                                    "Not enough memory to load driver", "Out of memory in scan fill",
                                    "Out of memory in flood fill", "Font file not found",
                                    "Not enough memory to load font", "Invalid graphics mode for selected driver",
                                    "Graphics error", "Graphics I/O error", "Invalid font file",
                                    "Invalid font number"};
    const int i = -ErrorCode;
    return strcpy(Result, i >= 0 && i < 15 ? m[i] : "Graphics error");
}

Void GraphDefaults(void) {
    vx1 = vy1 = 0, vx2 = W - 1, vy2 = H - 1, vclip = 1;
    cpx = cpy = 0;
    color = 15, bkcolor = 0;
    lstyle = SolidLn, lpattern = 0xFFFF, lthick = NormWidth;
    fpattern = SolidFill, fcolor = 15;
    tfont = DefaultFont, tdir = HorizDir, tsize = 1, thoriz = LeftText, tvert = TopText;
    wmode = CopyPut;
    for (int i = 0; i < 16; i++) SetPalette(i, ega_default[i]);
}

short GetMaxX(void) { return W - 1; }
short GetMaxY(void) { return H - 1; }
unsigned short GetMaxColor(void) { return 15; }
short GetPaletteSize(void) { return 16; }
Void GetAspectRatio(unsigned short *Xasp, unsigned short *Yasp) { *Xasp = 10000, *Yasp = 10000; }
Void SetAspectRatio(int Xasp, int Yasp) { (void)Xasp, (void)Yasp; }

Void SetColor(int Color) { color = Color & 15; }
unsigned short GetColor(void) { return (unsigned short)color; }
Void SetBkColor(int ColorNum) {
    bkcolor = 0;
    /* the background is palette entry 0 shown as that colour */
    fk_gfx_palette(0, ega_rgb(pal[ColorNum & 15]));
    pal[0] = pal[ColorNum & 15];
}
unsigned short GetBkColor(void) { return (unsigned short)bkcolor; }

Void SetPalette(int ColorNum, int Color) {
    if (ColorNum < 0 || ColorNum > 15) return;
    pal[ColorNum] = Color & 63;
    fk_gfx_palette(ColorNum, ega_rgb(Color & 63));
}
Void SetAllPalette(Anyptr Palette) {
    const PaletteType *p = (const PaletteType *)Palette;
    for (int i = 0; i < p->Size && i < 16; i++)
        if (p->Colors[i] >= 0) SetPalette(i, p->Colors[i]);
}
Void GetPalette(PaletteType *Palette) {
    Palette->Size = 16;
    for (int i = 0; i < 16; i++) Palette->Colors[i] = (short)pal[i];
}
PaletteType GetDefaultPalette(PaletteType *Palette) {
    Palette->Size = 16;
    for (int i = 0; i < 16; i++) Palette->Colors[i] = (short)ega_default[i];
    return *Palette;
}
/* VGA's DAC: 6 bits a channel */
Void SetRGBPalette(int ColorNum, int RedValue, int GreenValue, int BlueValue) {
    fk_gfx_palette(ColorNum & 255, (unsigned)(RedValue & 63) * 4 << 16 | (unsigned)(GreenValue & 63) * 4 << 8 |
                                       (unsigned)(BlueValue & 63) * 4);
}

Void SetViewPort(int x1, int y1, int x2, int y2, int Clip) {
    if (x1 < 0 || y1 < 0 || x2 >= W || y2 >= H || x1 > x2 || y1 > y2) {
        result = grError;
        return;
    }
    vx1 = x1, vy1 = y1, vx2 = x2, vy2 = y2, vclip = Clip;
    cpx = cpy = 0;
}
Void GetViewSettings(ViewPortType *ViewPort) {
    ViewPort->x1 = (short)vx1, ViewPort->y1 = (short)vy1, ViewPort->x2 = (short)vx2, ViewPort->y2 = (short)vy2;
    ViewPort->Clip = (boolean)vclip;
}
Void ClearViewPort(void) {
    for (int y = vy1; y <= vy2; y++) memset(fb + y * pitch + vx1, bkcolor, (size_t)(vx2 - vx1 + 1));
    fk_gfx_pace();
    cpx = cpy = 0;
}
Void ClearDevice(void) {
    if (!fb) return;
    for (int y = 0; y < H; y++) memset(fb + y * pitch, bkcolor, W);
    fk_gfx_pace();
    cpx = cpy = 0;
}

Void SetActivePage(int Page) { (void)Page; }
Void SetVisualPage(int Page) { (void)Page; }
Void SetGraphBufSize(int BufSize) { (void)BufSize; }
Void SetWriteMode(int WriteMode) { wmode = WriteMode == XORPut ? XORPut : CopyPut; }

Void PutPixel(int x, int y, int Pixel) {
    const int m = wmode;
    wmode = CopyPut;
    put(x, y, Pixel);
    wmode = m;
}
unsigned short GetPixel(int X, int Y) { return (unsigned short)get(X, Y); }

Void SetLineStyle(int LineStyle, int Pattern, int Thickness) {
    lstyle = LineStyle;
    lpattern = LineStyle == UserBitLn ? (Pattern & 0xFFFF) : line_patterns[LineStyle & 3];
    lthick = Thickness == ThickWidth ? ThickWidth : NormWidth;
}
Void GetLineSettings(LineSettingsType *LineInfo) {
    LineInfo->LineStyle = (unsigned short)lstyle, LineInfo->Pattern = (unsigned short)lpattern;
    LineInfo->Thickness = (unsigned short)lthick;
}

Void Line(int x1, int y1, int x2, int y2) { line(x1, y1, x2, y2); }
Void LineTo(int x, int y) {
    line(cpx, cpy, x, y);
    cpx = x, cpy = y;
}
Void LineRel(int Dx, int Dy) { LineTo(cpx + Dx, cpy + Dy); }
Void MoveTo(int x, int y) { cpx = x, cpy = y; }
Void MoveRel(int Dx, int Dy) { cpx += Dx, cpy += Dy; }
short GetX(void) { return (short)cpx; }
short GetY(void) { return (short)cpy; }

Void Rectangle(int x1, int y1, int x2, int y2) {
    line(x1, y1, x2, y1);
    line(x2, y1, x2, y2);
    line(x2, y2, x1, y2);
    line(x1, y2, x1, y1);
}

Void DrawPoly(int NumPoints, Anyptr PolyPoints) {
    const short *p = (const short *)PolyPoints;
    for (int i = 0; i + 1 < NumPoints; i++) line(p[2 * i], p[2 * i + 1], p[2 * i + 2], p[2 * i + 3]);
}

Void FillPoly(int NumPoints, Anyptr PolyPoints) {
    fill_poly(NumPoints, (const short *)PolyPoints);
    const short *p = (const short *)PolyPoints;
    for (int i = 0; i < NumPoints; i++)
        line(p[2 * i], p[2 * i + 1], p[2 * ((i + 1) % NumPoints)], p[2 * ((i + 1) % NumPoints) + 1]);
}

Void SetFillStyle(int Pattern, int Color) {
    fpattern = Pattern, fcolor = Color & 15;
}
Void SetFillPattern(uchar *Pattern, int Color) {
    memcpy(userfill, Pattern, 8);
    fpattern = UserFill, fcolor = Color & 15;
}
Void GetFillPattern(uchar *FillPattern) { memcpy(FillPattern, userfill, 8); }
Void GetFillSettings(FillSettingsType *FillInfo) {
    FillInfo->Pattern = (unsigned short)fpattern, FillInfo->Color = (unsigned short)fcolor;
}

Void Bar(int x1, int y1, int x2, int y2) {
    if (y1 > y2) {
        const int t = y1;
        y1 = y2, y2 = t;
    }
    for (int y = y1; y <= y2; y++) span(x1, x2, y);
}

Void Bar3D(int x1, int y1, int x2, int y2, int Depth, int Top) {
    Bar(x1, y1, x2, y2);
    Rectangle(x1, y1, x2, y2);
    if (Depth) {
        line(x2, y2, x2 + Depth, y2 - Depth * 3 / 4);
        line(x2 + Depth, y2 - Depth * 3 / 4, x2 + Depth, y1 - Depth * 3 / 4);
        line(x2, y1, x2 + Depth, y1 - Depth * 3 / 4);
        if (Top) {
            line(x1, y1, x1 + Depth, y1 - Depth * 3 / 4);
            line(x1 + Depth, y1 - Depth * 3 / 4, x2 + Depth, y1 - Depth * 3 / 4);
        }
    }
}

/* ---- curves: angles in degrees, counterclockwise from 3 o'clock ---- */

static void ellipse_pts(int X, int Y, int a0, int a1, int rx, int ry, bool fill_pie) {
    if (a1 < a0) a1 += 360;
    const int steps = (rx + ry) * 2 + 8;
    int px = 0, py = 0;
    short poly[2 * 130];
    int np = 0;
    if (fill_pie) poly[np * 2] = (short)X, poly[np * 2 + 1] = (short)Y, np++;
    for (int i = 0; i <= steps; i++) {
        const double a = (a0 + (double)(a1 - a0) * i / steps) * M_PI / 180.0;
        const int x = X + (int)lround(rx * cos(a)), y = Y - (int)lround(ry * sin(a));
        if (i && !fill_pie) line(px, py, x, y);
        if (fill_pie && np < 129 && (i % ((steps / 120) + 1) == 0 || i == steps))
            poly[np * 2] = (short)x, poly[np * 2 + 1] = (short)y, np++;
        px = x, py = y;
    }
    arc.X = (short)X, arc.Y = (short)Y;
    arc.Xstart = (short)(X + (int)lround(rx * cos(a0 * M_PI / 180))), arc.Ystart = (short)(Y - (int)lround(ry * sin(a0 * M_PI / 180)));
    arc.Xend = (short)px, arc.Yend = (short)py;
    if (fill_pie) {
        fill_poly(np, poly);
        for (int i = 0; i < np; i++) line(poly[2 * i], poly[2 * i + 1], poly[2 * ((i + 1) % np)], poly[2 * ((i + 1) % np) + 1]);
    }
}

Void Circle(int X, int Y, int Radius) {
    int x = Radius, y = 0, e = 1 - Radius;
    pat_bit = 0;
    while (x >= y) {
        put(X + x, Y + y, color), put(X - x, Y + y, color), put(X + x, Y - y, color), put(X - x, Y - y, color);
        put(X + y, Y + x, color), put(X - y, Y + x, color), put(X + y, Y - x, color), put(X - y, Y - x, color);
        y++;
        if (e < 0) e += 2 * y + 1;
        else x--, e += 2 * (y - x) + 1;
    }
}
Void Arc(int X, int Y, int StAngle, int EndAngle, int Radius) { ellipse_pts(X, Y, StAngle, EndAngle, Radius, Radius, false); }
Void Ellipse(int X, int Y, int StAngle, int EndAngle, int XRadius, int YRadius) {
    ellipse_pts(X, Y, StAngle, EndAngle, XRadius, YRadius, false);
}
Void FillEllipse(int X, int Y, int XRadius, int YRadius) {
    for (int dy = -YRadius; dy <= YRadius; dy++) {
        const double t = 1.0 - (double)dy * dy / ((double)YRadius * YRadius + 1e-9);
        const int dx = (int)(XRadius * sqrt(t > 0 ? t : 0));
        span(X - dx, X + dx, Y + dy);
    }
    ellipse_pts(X, Y, 0, 360, XRadius, YRadius, false);
}
Void PieSlice(int x, int y, int StAngle, int EndAngle, int Radius) {
    ellipse_pts(x, y, StAngle, EndAngle, Radius, Radius, true);
}
Void Sector(int x, int y, int StAngle, int EndAngle, int XRadius, int YRadius) {
    ellipse_pts(x, y, StAngle, EndAngle, XRadius, YRadius, true);
}
Void GetArcCoords(ArcCoordsType *ArcCoords) { *ArcCoords = arc; }

/* FloodFill: from (x, y) out to the border colour, a span at a time */
Void FloodFill(int x, int y, int Border) {
    if (!fb || get(x, y) == Border) return;
    const int w = vx2 - vx1 + 1, h = vy2 - vy1 + 1;
    uint8_t *seen = calloc((size_t)(w * h + 7) / 8, 1);
    int *stack = malloc(sizeof(int) * 2 * 4096);
    if (!seen || !stack) {
        free(seen), free(stack);
        result = grNoFloodMem;
        return;
    }
    int sp = 0;
    stack[sp++] = x, stack[sp++] = y;
#define SEEN(px, py) (seen[((py) * w + (px)) >> 3] & (1 << (((py) * w + (px)) & 7)))
#define MARK(px, py) (seen[((py) * w + (px)) >> 3] |= (uint8_t)(1 << (((py) * w + (px)) & 7)))
    while (sp) {
        const int py = stack[--sp], px0 = stack[--sp];
        if (py < 0 || py >= h || px0 < 0 || px0 >= w || SEEN(px0, py) || get(px0, py) == Border) continue;
        int l = px0, r = px0;
        while (l > 0 && get(l - 1, py) != Border && !SEEN(l - 1, py)) l--;
        while (r < w - 1 && get(r + 1, py) != Border && !SEEN(r + 1, py)) r++;
        for (int i = l; i <= r; i++) MARK(i, py);
        span(l, r, py);
        for (int d = -1; d <= 1; d += 2) {
            const int ny = py + d;
            if (ny < 0 || ny >= h) continue;
            for (int i = l; i <= r; i++)
                if (!SEEN(i, ny) && get(i, ny) != Border && (i == l || get(i - 1, ny) == Border || SEEN(i - 1, ny)) &&
                    sp < 2 * 4096 - 2)
                    stack[sp++] = i, stack[sp++] = ny;
        }
    }
#undef SEEN
#undef MARK
    free(seen), free(stack);
}

/* ---- text: the 8x8 font, and the BGI's stroked fonts read from the card ---- */

/* the BGI's sizes for stroked fonts, CharSize 1..10 (4 is the font as drawn): mult/div */
static const uint8_t stroke_scale[11][2] = {{1, 1}, {3, 5}, {2, 3}, {3, 4}, {1, 1}, {4, 3},
                                            {5, 3}, {2, 1}, {5, 2}, {3, 1}, {4, 1}};

/* a stroked font (lang/pascal/mkfonts.py's file): read when first asked for */
typedef struct {
    int base, cap, dec, n;
    const uint8_t *w;
    const uint16_t *off;
    const int8_t *seg;
} sfont_t;
static sfont_t sfont[11];
static const char *const sfont_name[11] = {"", "trip", "litt", "sans", "goth", "scri",
                                           "simp", "tscr", "lcom", "euro", "bold"};

static const sfont_t *stroke_font(int f) {
    if (f < 1 || f > 10) return NULL;
    sfont_t *s = &sfont[f];
    if (s->n) return s;
    char path[64];
    snprintf(path, sizeof path, "/frankdev/lang/pascal/bgi/%s.fnt", sfont_name[f]);
    FILE *fp = fopen(path, "rb");
    if (!fp) return NULL;
    fseek(fp, 0, SEEK_END);
    const long len = ftell(fp);
    fseek(fp, 0, SEEK_SET);
    uint8_t *d = len > 10 ? malloc((size_t)len) : NULL;
    const int ok = d && fread(d, 1, (size_t)len, fp) == (size_t)len && !memcmp(d, "FKBF", 4) && d[4] == 1;
    fclose(fp);
    if (!ok) {
        free(d);
        return NULL;
    }
    s->base = (int8_t)d[5], s->cap = (int8_t)d[6], s->dec = (int8_t)d[7], s->n = d[8] | d[9] << 8;
    s->w = d + 10;
    s->off = (const uint16_t *)(d + ((10 + s->n + 1) & ~1));   /* (a pad byte keeps it even) */
    s->seg = (const int8_t *)(s->off + s->n + 1);
    return s;
}

/* the scale, as mult/div: the 8x8 font's whole times; a stroked font's from the table, or SetUserCharSize's */
static void scale(int *mx, int *dx, int *my, int *dy) {
    if (tfont == DefaultFont) {
        *mx = *my = tsize < 1 ? 1 : tsize, *dx = *dy = 1;
    } else if (tsize == 0) {
        *mx = tmx, *dx = tdx ? tdx : 1, *my = tmy, *dy = tdy ? tdy : 1;
    } else {
        const int i = tsize > 10 ? 10 : tsize;
        *mx = *my = stroke_scale[i][0], *dx = *dy = stroke_scale[i][1];
    }
}

Void SetTextStyle(int Font, int Direction, int CharSize) {
    tfont = Font, tdir = Direction, tsize = CharSize < 0 ? 1 : CharSize;
    if (tfont != DefaultFont && !stroke_font(tfont)) {   /* the BGI: no such font, the 8x8 one */
        result = (short)(tfont > 10 ? grInvalidFontNum : grFontNotFound);
        tfont = DefaultFont;
    }
    if (tfont == DefaultFont && tsize < 1) tsize = 1;
}
Void SetTextJustify(int Horiz, int Vert) { thoriz = Horiz, tvert = Vert; }
Void SetUserCharSize(int MultX, int DivX, int MultY, int DivY) { tmx = MultX, tdx = DivX, tmy = MultY, tdy = DivY; }
Void GetTextSettings(TextSettingsType *TextInfo) {
    TextInfo->Font = (unsigned short)tfont, TextInfo->Direction = (unsigned short)tdir;
    TextInfo->CharSize = (unsigned short)tsize, TextInfo->Horiz = (unsigned short)thoriz;
    TextInfo->Vert = (unsigned short)tvert;
}

/* the text's length along its line, unscaled (the 8x8 font: 8 a character, all 256) */
static int raw_width(const char *t) {
    const sfont_t *f = tfont == DefaultFont ? NULL : stroke_font(tfont);
    int w = 0;
    for (; *t; t++) {
        const int c = (unsigned char)*t - 32;
        w += !f ? 8 : c >= 0 && c < f->n ? f->w[c] : 0;
    }
    return w;
}
unsigned short TextWidth(Char *TextString) {
    int mx, dx, my, dy;
    scale(&mx, &dx, &my, &dy);
    return (unsigned short)(raw_width(TextString) * mx / dx);
}
/* the height of a capital: the 8x8 font's 8, a stroked font's cap (where justification aligns) */
static int raw_height(void) {
    const sfont_t *f = tfont == DefaultFont ? NULL : stroke_font(tfont);
    return f ? f->cap : 8;
}
/* the BGI's: the 8x8 font's 8, a stroked font's whole line (capital and descender) */
unsigned short TextHeight(Char *TextString) {
    (void)TextString;
    int mx, dx, my, dy;
    scale(&mx, &dx, &my, &dy);
    const sfont_t *f = tfont == DefaultFont ? NULL : stroke_font(tfont);
    return (unsigned short)((f ? f->cap + f->dec : 8) * my / dy);
}
short InstallUserFont(Char *FontFileName) {
    /* a .CHR file's name: its font, when one of the BGI's (in /frankdev/lang/pascal/bgi) */
    char n[16] = {0};
    const char *b = strrchr(FontFileName, '/');
    b = b ? b + 1 : FontFileName;
    for (int i = 0; i < 4 && b[i] && b[i] != '.'; i++) n[i] = (char)(b[i] | 0x20);
    for (int f = 1; f <= 10; f++)
        if (!strcmp(n, sfont_name[f])) return (short)f;
    result = grFontNotFound;
    return DefaultFont;
}
short InstallUserDriver(Char *Name, Anyptr AutoDetectPtr) {
    (void)Name, (void)AutoDetectPtr;
    return VGA;
}
short RegisterBGIdriver(Anyptr driver) {
    (void)driver;
    return VGA;
}
short RegisterBGIfont(Anyptr font) {
    (void)font;
    return DefaultFont;
}

/* text space (u along the line, v down from the top of a capital) to the screen */
static int org_x, org_y;
static void to_screen(int u, int v, int *x, int *y) {
    if (tdir == HorizDir) *x = org_x + u, *y = org_y + v;
    else *x = org_x + v, *y = org_y - u;
}

static void draw_text(int X, int Y, const char *s) {
    int mx, dx, my, dy;
    scale(&mx, &dx, &my, &dy);
    const int w = raw_width(s) * mx / dx, h = raw_height() * my / dy;
    /* the justification moves the box (horizontal text; vertical: turned); a stroked
     * font's box is its capitals' (BottomText: the baseline) */
    if (tdir == HorizDir) {
        org_x = X - (thoriz == CenterText ? w / 2 : thoriz == RightText ? w : 0);
        org_y = Y - (tvert == CenterText ? h / 2 : tvert == BottomText ? h : 0);
    } else {
        org_x = X - (thoriz == CenterText ? h / 2 : thoriz == RightText ? h : 0);
        org_y = Y + (tvert == CenterText ? w / 2 : tvert == TopText ? w : 0);
    }
    const sfont_t *f = tfont == DefaultFont ? NULL : stroke_font(tfont);
    if (f) {
        /* strokes, solid and thin whatever the line style */
        const int keep_pattern = lpattern, keep_thick = lthick;
        lpattern = 0xFFFF, lthick = 1;
        const int top = f->base - f->cap;
        int pen = 0;
        for (; *s; s++) {
            const int c = (unsigned char)*s - 32;
            if (c < 0 || c >= f->n) continue;
            for (int k = f->off[c]; k < f->off[c + 1]; k++) {
                const int8_t *g = &f->seg[k * 4];
                int x0, y0, x1, y1;
                to_screen((pen + g[0]) * mx / dx, (g[1] - top) * my / dy, &x0, &y0);
                to_screen((pen + g[2]) * mx / dx, (g[3] - top) * my / dy, &x1, &y1);
                line(x0, y0, x1, y1);
            }
            pen += f->w[c];
        }
        lpattern = keep_pattern, lthick = keep_thick;
        return;
    }
    const int n = (int)strlen(s);
    for (int i = 0; i < n; i++) {
        const uint8_t *g = &ibm_bios_8x8[(unsigned char)s[i] * 8];   /* (code page 437) */
        for (int col = 0; col < 8; col++)
            for (int row = 0; row < 8; row++) {
                if (!(g[row] & (0x80 >> col))) continue;
                for (int a = 0; a < mx; a++)
                    for (int b = 0; b < my; b++) {
                        int x, y;
                        to_screen((i * 8 + col) * mx + a, row * my + b, &x, &y);
                        put(x, y, color);
                    }
            }
    }
}

Void OutTextXY(int X, int Y, Char *TextString) { draw_text(X, Y, TextString); }
Void OutText(Char *TextString) {
    draw_text(cpx, cpy, TextString);
    if (tdir == HorizDir && thoriz == LeftText) cpx += TextWidth(TextString);
}

/* ---- images: two words (width-1, height-1), then a byte a pixel ---- */

unsigned short ImageSize(int x1, int y1, int x2, int y2) {
    const long n = 4L + (long)(abs(x2 - x1) + 1) * (abs(y2 - y1) + 1);
    return (unsigned short)(n > 65535 ? 0 : n);
}
Void GetImage(int x1, int y1, int x2, int y2, Anyptr BitMap) {
    unsigned short *hd = (unsigned short *)BitMap;
    const int w = x2 - x1 + 1, h = y2 - y1 + 1;
    hd[0] = (unsigned short)(w - 1), hd[1] = (unsigned short)(h - 1);
    uint8_t *p = (uint8_t *)BitMap + 4;
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) *p++ = (uint8_t)get(x1 + x, y1 + y);
}
Void PutImage(int x, int y, Anyptr BitMap, int BitBlt) {
    const unsigned short *hd = (const unsigned short *)BitMap;
    const int w = hd[0] + 1, h = hd[1] + 1;
    const uint8_t *p = (const uint8_t *)BitMap + 4;
    const int m = wmode;
    wmode = CopyPut;
    for (int j = 0; j < h; j++)
        for (int i = 0; i < w; i++) {
            const int s = *p++, d = get(x + i, y + j);
            int c = s;
            switch (BitBlt) {
                case XORPut: c = d ^ s; break;
                case OrPut: c = d | s; break;
                case AndPut: c = d & s; break;
                case NotPut: c = ~s & 15; break;
                default: break;
            }
            put(x + i, y + j, c);
        }
    wmode = m;
}
