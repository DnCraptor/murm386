/*
 * frank-dev — uLisp (David Johnson-Davies', third_party/ulisp, MIT) as a
 * program on the card:
 *
 *   ulisp.elf [file.lsp [args]]    the file's forms evaluated, or the REPL
 *
 * The sketch is compiled here, after the Arduino it expects (Arduino.h):
 * Serial the screen and keys, the pins the expansion header's, SD the card
 * (with-sd-card, save-image, directory), tft fk's 320x240 picture in 16 bits.
 * Its workspace (250,000 objects) is in PSRAM. A file's error tells the IDE
 * the line of the form it was in (fk_error_at).
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <dirent.h>
#include <unistd.h>
#include <setjmp.h>
#include <sys/stat.h>

#include "Arduino.h"
#include "SPI.h"
#include "Wire.h"

uint32_t frank_stack_low;

/* ---- time, pins ---- */

unsigned long millis(void) { return (unsigned long)(fk_time_us() / 1000); }
unsigned long micros(void) { return (unsigned long)fk_time_us(); }
void delay(unsigned long ms) { fk_sleep_ms((unsigned)ms); }
void delayMicroseconds(unsigned int us) {
    const unsigned long long end = fk_time_us() + us;
    while (fk_time_us() < end) {}
}
void yield(void) { fk_yield(); }
void pinMode(int pin, int mode) { fk_gpio_mode(pin, mode); }
void digitalWrite(int pin, int v) { fk_gpio_write(pin, v); }
int digitalRead(int pin) { return fk_gpio_read(pin); }
int analogRead(int pin) {
    (void)pin;
    return 0;
}
void analogWrite(int pin, int v) {
    if (v <= 0) fk_pwm_stop(pin);
    else fk_pwm_start(pin, 1000, (unsigned)(v > 255 ? 1000 : v * 1000 / 255));
}
void analogReadResolution(int bits) { (void)bits; }
void analogWriteResolution(int bits) { (void)bits; }
void tone(int pin, unsigned int hz, unsigned long ms) {
    (void)pin;
    fk_beep(hz, ms ? (unsigned)ms : 200);
}
void noTone(int pin) { (void)pin; }
long random(long max) { return max > 0 ? (long)((unsigned long)rand() % (unsigned long)max) : 0; }
long random(long min, long max) { return max > min ? min + random(max - min) : min; }
void randomSeed(unsigned long seed) { srand((unsigned)seed); }
int digitalPinToInterrupt(int pin) { return pin; }
void shiftOut(int data, int clock, int order, uint8_t v) {
    for (int i = 0; i < 8; i++) {
        const int bit = order == LSBFIRST ? (v >> i) & 1 : (v >> (7 - i)) & 1;
        fk_gpio_write(data, bit);
        fk_gpio_write(clock, 1);
        fk_gpio_write(clock, 0);
    }
}
uint8_t shiftIn(int data, int clock, int order) {
    uint8_t v = 0;
    for (int i = 0; i < 8; i++) {
        fk_gpio_write(clock, 1);
        const int bit = fk_gpio_read(data);
        fk_gpio_write(clock, 0);
        v |= (uint8_t)(bit << (order == LSBFIRST ? i : 7 - i));
    }
    return v;
}

/* ---- the console: keys as uLisp's line editor takes them ---- */

static uint8_t kq[64];
static int kq_r, kq_w;
/* a script's forms are read from the file, not the keys */
static FILE *script_in;
static int script_line = 1;

static void kq_put(uint8_t c) {
    const int n = (kq_w + 1) % (int)sizeof kq;
    if (n != kq_r) kq[kq_w] = c, kq_w = n;
}

static void kbpoll(void) {
    fk_key_t k;
    while (fk_key_get(&k)) {
        const unsigned c = k.code;
        if (c == FK_KEY_ENTER) kq_put('\r');
        else if (c == FK_KEY_BS) kq_put(8);
        else if (c == FK_KEY_ESC || c == FK_KEY_BREAK) kq_put('~');     /* uLisp's escape */
        else if (c == FK_KEY_UP) kq_put('\x05');                       /* REPEATLINE: the last line again */
        else if (c == FK_KEY_TAB) kq_put('\t');
        else if (c < 0x80) kq_put((uint8_t)c);
        else if (c < 0x800) kq_put((uint8_t)(0xC0 | c >> 6)), kq_put((uint8_t)(0x80 | (c & 0x3F)));
        else if (c < 0x110000) {
            kq_put((uint8_t)(0xE0 | c >> 12)), kq_put((uint8_t)(0x80 | ((c >> 6) & 0x3F)));
            kq_put((uint8_t)(0x80 | (c & 0x3F)));
        }
    }
}

SerialFrank Serial, Serial1;

void SerialFrank::flush() { fflush(stdout); }
int SerialFrank::available() {
    if (this != &Serial) return 0;
    static unsigned long long next;
    const unsigned long long now = fk_time_us();
    if (kq_r == kq_w && now >= next) {
        next = now + 5000;
        fflush(stdout);
        fk_yield();
        kbpoll();
    }
    return kq_r != kq_w;
}
int SerialFrank::read() {
    if (this != &Serial || kq_r == kq_w) return -1;
    const int c = kq[kq_r];
    kq_r = (kq_r + 1) % (int)sizeof kq;
    return c;
}
int SerialFrank::peek() { return available() ? kq[kq_r] : -1; }
size_t SerialFrank::write(uint8_t c) {
    if (this != &Serial) return 1;
    if (c == '\r') return 1;     /* uLisp sends \r\n: the screen's newline is \n */
    putchar(c);
    return 1;
}
size_t SerialFrank::print(const char *s) {
    size_t n = 0;
    while (*s) n += write((uint8_t)*s++);
    return n;
}
size_t SerialFrank::print(long v) {
    char b[24];
    snprintf(b, sizeof b, "%ld", v);
    return print(b);
}
size_t SerialFrank::println(const char *s) { return print(s) + write('\n'); }

/* ---- the card ---- */

SDFrank SD;

File SDFrank::open(const char *path, int mode) {
    File f;
    memset(&f, 0, sizeof f);
    snprintf(f.nm, sizeof f.nm, "%s", strrchr(path, '/') ? strrchr(path, '/') + 1 : path);
    struct stat st;
    if (stat(path, &st) == 0 && S_ISDIR(st.st_mode)) {
        f.dir = opendir(path);
        return f;
    }
    const char *m = "rb";
    if (mode & O_TRUNC) m = "w+b";
    else if (mode & O_APPEND) m = "ab";
    else if (mode & O_RDWR) m = (mode & O_CREAT) && stat(path, &st) ? "w+b" : "r+b";
    f.f = fopen(path, m);
    return f;
}
bool SDFrank::exists(const char *path) {
    struct stat st;
    return stat(path, &st) == 0;
}
bool SDFrank::remove(const char *path) { return ::remove(path) == 0; }
bool SDFrank::mkdir(const char *path) { return ::mkdir(path, 0777) == 0; }
bool SDFrank::rmdir(const char *path) { return ::rmdir(path) == 0; }

int File::read() {
    if (!f) return -1;
    const int c = fgetc(f);
    return c == EOF ? -1 : c;
}
size_t File::write(uint8_t c) { return f && fputc(c, f) != EOF ? 1 : 0; }
size_t File::write(const uint8_t *b, size_t n) { return f ? fwrite(b, 1, n, f) : 0; }
int File::available() {
    if (!f) return 0;
    const int c = fgetc(f);
    if (c == EOF) return 0;
    ungetc(c, f);
    return 1;
}
int File::peek() {
    const int c = f ? fgetc(f) : EOF;
    if (c != EOF) ungetc(c, f);
    return c == EOF ? -1 : c;
}
void File::close() {
    if (f) fclose(f);
    if (dir) closedir((DIR *)dir);
    f = NULL, dir = NULL;
}
unsigned long File::size() {
    if (!f) return 0;
    const long p = ftell(f);
    fseek(f, 0, SEEK_END);
    const long n = ftell(f);
    fseek(f, p, SEEK_SET);
    return (unsigned long)n;
}
bool File::seek(unsigned long pos) { return f && fseek(f, (long)pos, SEEK_SET) == 0; }
unsigned long File::position() { return f ? (unsigned long)ftell(f) : 0; }
File File::openNextFile() {
    File e;
    memset(&e, 0, sizeof e);
    if (!dir) return e;
    struct dirent *d;
    while ((d = readdir((DIR *)dir)) != NULL && (!strcmp(d->d_name, ".") || !strcmp(d->d_name, ".."))) {}
    if (!d) return e;
    snprintf(e.nm, sizeof e.nm, "%s", d->d_name);
    e.f = fopen(d->d_name, "rb");    /* (only its name is used) */
    if (!e.f) e.dir = (void *)1;     /* a directory: shown, not opened */
    return e;
}

/* ---- I2C, SPI ---- */

TwoWire Wire;
SPIClass SPI;

void TwoWire::begin() { fk_i2c_open(100000); }
void TwoWire::end() { fk_i2c_close(); }
void TwoWire::setClock(unsigned long hz) { fk_i2c_open((unsigned)hz); }
void TwoWire::beginTransmission(uint8_t a) { addr = a, n = 0; }
size_t TwoWire::write(uint8_t c) {
    if (n >= sizeof buf) return 0;
    buf[n++] = c;
    return 1;
}
uint8_t TwoWire::endTransmission(bool stop) {
    const int r = fk_i2c_write(addr, buf, n, !stop);
    n = 0;
    return r < 0 ? 4 : 0;
}
uint8_t TwoWire::requestFrom(uint8_t a, uint8_t count, bool stop) {
    if (count > sizeof buf) count = sizeof buf;
    const int r = fk_i2c_read(a, buf, count, !stop);
    pos = 0, len = r < 0 ? 0 : count;
    return len;
}
int TwoWire::read() { return pos < len ? buf[pos++] : -1; }
int TwoWire::available() { return len - pos; }

static unsigned spi_hz = 1000000;
static int spi_mode;
void SPIClass::end() { fk_spi_close(); }
void SPIClass::beginTransaction(SPISettings s) {
    spi_hz = (unsigned)s.clock, spi_mode = s.mode;
    fk_spi_open(spi_hz, spi_mode);
}
void SPIClass::endTransaction() {}
uint8_t SPIClass::transfer(uint8_t b) {
    uint8_t r = 0;
    fk_spi_transfer(&b, &r, 1);
    return r;
}

/* ---- graphics: fk's 320x240 picture of BGR555, the colours given as RGB565 ---- */

GfxFrank tft;
static bool gfx_on;
static int16_t cur_x, cur_y;
static uint16_t txt_fg = 0xFFFF, txt_bg = 0xFFFF;   /* bg = fg: transparent, as Adafruit's */

static bool gfx_ready(void) {
    if (!gfx_on) gfx_on = fk_gfx_open(320, 240, 16) != NULL;
    return gfx_on;
}
static int col(uint16_t c) { return (c >> 11) | ((c >> 6) & 0x1F) << 5 | (c & 0x1F) << 10; }

int16_t GfxFrank::width() { return 320; }
int16_t GfxFrank::height() { return 240; }
void GfxFrank::drawPixel(int16_t x, int16_t y, uint16_t c) {
    if (gfx_ready()) fk_gfx_pixel(x, y, col(c));
}
uint16_t GfxFrank::readPixel(int16_t x, int16_t y) {
    if (!gfx_on) return 0;
    const int v = fk_gfx_get(x, y);
    if (v < 0) return 0;
    return (uint16_t)((v & 0x1F) << 11 | ((v >> 5) & 0x1F) << 6 | ((v >> 10) & 0x1F));
}
void GfxFrank::drawLine(int16_t x0, int16_t y0, int16_t x1, int16_t y1, uint16_t c) {
    if (gfx_ready()) fk_gfx_line(x0, y0, x1, y1, col(c));
}
void GfxFrank::drawRect(int16_t x, int16_t y, int16_t w, int16_t h, uint16_t c) {
    if (gfx_ready()) fk_gfx_rect(x, y, w, h, col(c));
}
void GfxFrank::fillRect(int16_t x, int16_t y, int16_t w, int16_t h, uint16_t c) {
    if (gfx_ready()) fk_gfx_fill(x, y, w, h, col(c));
}
void GfxFrank::fillScreen(uint16_t c) {
    if (gfx_ready()) fk_gfx_clear(col(c));
}
void GfxFrank::drawCircle(int16_t x, int16_t y, int16_t r, uint16_t c) {
    if (gfx_ready()) fk_gfx_circle(x, y, r, col(c));
}
void GfxFrank::fillCircle(int16_t x, int16_t y, int16_t r, uint16_t c) {
    if (gfx_ready()) fk_gfx_disc(x, y, r, col(c));
}
void GfxFrank::drawRoundRect(int16_t x, int16_t y, int16_t w, int16_t h, int16_t r, uint16_t c) {
    if (!gfx_ready()) return;
    const int k = col(c);
    fk_gfx_line(x + r, y, x + w - 1 - r, y, k);
    fk_gfx_line(x + r, y + h - 1, x + w - 1 - r, y + h - 1, k);
    fk_gfx_line(x, y + r, x, y + h - 1 - r, k);
    fk_gfx_line(x + w - 1, y + r, x + w - 1, y + h - 1 - r, k);
    /* the corners: quarter circles */
    for (int i = 0; i <= 90; i += 3) {
        const float a = (float)i * 3.14159265f / 180.0f;
        const int dx = (int)(r * cosf(a) + 0.5f), dy = (int)(r * sinf(a) + 0.5f);
        fk_gfx_pixel(x + w - 1 - r + dx, y + r - dy, k);
        fk_gfx_pixel(x + r - dx, y + r - dy, k);
        fk_gfx_pixel(x + r - dx, y + h - 1 - r + dy, k);
        fk_gfx_pixel(x + w - 1 - r + dx, y + h - 1 - r + dy, k);
    }
}
void GfxFrank::fillRoundRect(int16_t x, int16_t y, int16_t w, int16_t h, int16_t r, uint16_t c) {
    if (!gfx_ready()) return;
    const int k = col(c);
    fk_gfx_fill(x, y + r, w, h - 2 * r, k);
    for (int j = 0; j < r; j++) {
        const int dy = r - j;
        const int dx = r - (int)sqrtf((float)(r * r - dy * dy));
        fk_gfx_fill(x + dx, y + j, w - 2 * dx, 1, k);
        fk_gfx_fill(x + dx, y + h - 1 - j, w - 2 * dx, 1, k);
    }
}
void GfxFrank::drawTriangle(int16_t x0, int16_t y0, int16_t x1, int16_t y1, int16_t x2, int16_t y2, uint16_t c) {
    if (!gfx_ready()) return;
    const int k = col(c);
    fk_gfx_line(x0, y0, x1, y1, k);
    fk_gfx_line(x1, y1, x2, y2, k);
    fk_gfx_line(x2, y2, x0, y0, k);
}
void GfxFrank::fillTriangle(int16_t x0, int16_t y0, int16_t x1, int16_t y1, int16_t x2, int16_t y2, uint16_t c) {
    if (!gfx_ready()) return;
    const int k = col(c);
    /* sorted by y, then spans */
    if (y0 > y1) { int16_t t = y0; y0 = y1; y1 = t; t = x0; x0 = x1; x1 = t; }
    if (y1 > y2) { int16_t t = y1; y1 = y2; y2 = t; t = x1; x1 = x2; x2 = t; }
    if (y0 > y1) { int16_t t = y0; y0 = y1; y1 = t; t = x0; x0 = x1; x1 = t; }
    for (int y = y0; y <= y2; y++) {
        int xa = y2 != y0 ? x0 + (x2 - x0) * (y - y0) / (y2 - y0) : x0, xb;
        if (y < y1) xb = y1 != y0 ? x0 + (x1 - x0) * (y - y0) / (y1 - y0) : x0;
        else xb = y2 != y1 ? x1 + (x2 - x1) * (y - y1) / (y2 - y1) : x1;
        if (xa > xb) { const int t = xa; xa = xb; xb = t; }
        fk_gfx_fill(xa, y, xb - xa + 1, 1, k);
    }
}
void GfxFrank::drawChar(int16_t x, int16_t y, unsigned char ch, uint16_t c, uint16_t bg, uint8_t size) {
    (void)size;
    if (!gfx_ready()) return;
    const char s[2] = {(char)ch, 0};
    fk_gfx_text(x, y, s, col(c), bg == c ? -1 : col(bg));
}
void GfxFrank::setCursor(int16_t x, int16_t y) { cur_x = x, cur_y = y; }
void GfxFrank::setTextColor(uint16_t c) { txt_fg = txt_bg = c; }
void GfxFrank::setTextColor(uint16_t c, uint16_t bg) { txt_fg = c, txt_bg = bg; }
void GfxFrank::setTextSize(uint8_t s) { (void)s; }
void GfxFrank::setTextWrap(bool w) { (void)w; }
size_t GfxFrank::write(uint8_t ch) {
    if (!gfx_ready()) return 0;
    if (ch == '\n') {
        cur_x = 0, cur_y += 16;
        return 1;
    }
    if (ch == '\r') return 1;
    drawChar(cur_x, cur_y, ch, txt_fg, txt_bg, 1);
    cur_x += 8;
    if (cur_x > 312) cur_x = 0, cur_y += 16;
    return 1;
}

/* the picture stays until a key, then the text screen is back */
void frank_gfx_done(void) {
    if (!gfx_on) return;
    fflush(stdout);
    fk_key_t k;
    while (fk_key_get(&k)) {}
    fk_key_wait(&k);
    fk_gfx_close();
    gfx_on = false;
}

/* ---- uLisp itself ---- */

#include "ulisp-gen.cpp"     /* third_party/ulisp/ulisp-arm.ino with its prototypes (proto.py) */

/* the file's characters, counted into lines; a comment ends at the line's
 * end, as Common Lisp's (uLisp's reader skips to the next "(", made for a
 * comment typed before a form) */
static bool in_string;
static int gfile(void) {
    int c = fgetc(script_in);
    if (c == '"') in_string = !in_string;
    else if (c == '\\' && in_string) {
        const int d = fgetc(script_in);
        if (d != EOF) ungetc(d, script_in);
    } else if (c == ';' && !in_string) {
        while ((c = fgetc(script_in)) != EOF && c != '\n') {}
    } else if (c == '#' && !in_string) {        /* #| block |# */
        const int d = fgetc(script_in);
        if (d == '|') {
            int p = 0;
            while ((c = fgetc(script_in)) != EOF && !(p == '|' && c == '#')) {
                if (c == '\n') script_line++;
                p = c;
            }
            c = ' ';
        } else if (d != EOF) {
            ungetc(d, script_in);
        }
    }
    if (c == '\n') script_line++;
    return c == EOF ? -1 : c;
}

static jmp_buf script_jmp;
static int form_line;

/* every form of the file, as load does them; 0, or 1 after an error */
static int run_file(const char *path) {
    script_in = fopen(path, "rb");
    if (!script_in) {
        printf("ulisp: %s: no such file\n", path);
        return 2;
    }
    initworkspace();
    initenv();
    initsleep();
    setflag(NOECHO);
    handler = &script_jmp;
    if (setjmp(script_jmp)) {
        fflush(stdout);
        fk_error_at(path, form_line, "uLisp: an error in the form here");
        fclose(script_in);
        frank_gfx_done();
        return 1;
    }
    for (;;) {
        /* the line the next form starts on */
        int c;
        for (;;) {
            c = fgetc(script_in);
            if (c == ';') {
                while ((c = fgetc(script_in)) != EOF && c != '\n') {}
            }
            if (c == '\n') script_line++;
            if (c != ' ' && c != '\t' && c != '\r' && c != '\n') break;
        }
        if (c == EOF) break;
        ungetc(c, script_in);
        form_line = script_line;
        object *line = readmain(gfile);
        if (line == nil && feof(script_in)) break;
        if (line == (object *)KET) error2("unmatched right bracket");
        protect(line);
        eval(line, NULL);
        unprotect();
    }
    fclose(script_in);
    fflush(stdout);
    frank_gfx_done();
    return 0;
}

int main(int argc, char **argv) {
    uintptr_t lim;
    __asm volatile("mrs %0, msplim" : "=r"(lim));
    char here;
    frank_stack_low = lim ? (uint32_t)lim + 2048 : (uint32_t)(uintptr_t)&here - 48 * 1024;
    srand((unsigned)fk_time_us());
    if (argc > 1) return run_file(argv[1]);
    printf("uLisp 4.9c for frank-dev: Esc stops a program, (exit) or Ctrl+C ends; the picture: tft (320x240)\n");
    setup();
    for (;;) loop();
}
