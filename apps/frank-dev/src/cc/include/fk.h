/* frank-dev: <fk.h>, the firmware's API for programs: the text screen, keys,
 * time, graphics, sound, the clock, the mouse and pads, the expansion header.
 * Strings are UTF-8; a character is a Unicode code point; an attribute is the
 * PC's: background << 4 | foreground, 16 colours.
 * Calls into the firmware keep the board alive: a long loop that calls none
 * should call fk_yield() now and then, or Ctrl+Break cannot stop it. */
#ifndef _FK_H
#define _FK_H

/* ---- system ---- */
#ifdef __cplusplus
extern "C" {
#endif
void fk_yield(void);
int fk_break_requested(void);
unsigned long long fk_time_us(void);
/* an interpreter's script failed here: the IDE shows it and jumps to the line (line 0: no place) */
void fk_error_at(const char *file, int line, const char *msg);
/* any function the firmware gives programs, by its name (NULL: none) */
void *fk_sym(const char *name);
void fk_sleep_ms(unsigned ms);

/* ---- keys ---- */
typedef struct {
    unsigned code;          /* a character, or FK_KEY_* */
    unsigned char mods;     /* FK_MOD_* */
    unsigned char hid;      /* the HID usage */
    unsigned char pad[2];
} fk_key_t;
#define FK_KEY_BS 0x08
#define FK_KEY_TAB 0x09
#define FK_KEY_ENTER 0x0D
#define FK_KEY_ESC 0x1B
enum {
    FK_KEY_UP = 0x110000, FK_KEY_DOWN, FK_KEY_LEFT, FK_KEY_RIGHT, FK_KEY_HOME, FK_KEY_END, FK_KEY_PGUP,
    FK_KEY_PGDN, FK_KEY_INS, FK_KEY_DEL, FK_KEY_F1, FK_KEY_F2, FK_KEY_F3, FK_KEY_F4, FK_KEY_F5, FK_KEY_F6,
    FK_KEY_F7, FK_KEY_F8, FK_KEY_F9, FK_KEY_F10, FK_KEY_F11, FK_KEY_F12, FK_KEY_BREAK,
};
#define FK_MOD_SHIFT 1
#define FK_MOD_CTRL 2
#define FK_MOD_ALT 4
int fk_key_get(fk_key_t *k);      /* 1 and *k, or 0 when no key is waiting */
void fk_key_wait(fk_key_t *k);

/* ---- the text screen ---- */
int fk_text_cols(void);
int fk_text_rows(void);
void fk_text_put(int x, int y, unsigned cp, int attr);
int fk_text_puts(int x, int y, const char *s, int attr);
void fk_text_fill(int x, int y, int w, int h, unsigned cp, int attr);
void fk_text_attr(int attr);       /* for printf and the like */
void fk_text_goto(int x, int y);   /* where printf writes next */
void fk_text_where(int *x, int *y); /* where that is now (in the window) */
void fk_text_window(int x, int y, int w, int h);   /* printf's window; w 0: the screen */
void fk_text_at(int x, int y);     /* the cursor in the window */
void fk_text_clear(int attr);
void fk_text_cursor(int on);
void fk_color(int index, unsigned rgb);   /* 0xRRGGBB */

/* ---- keys held: every key going down and up, as HID usages ---- */
typedef struct {
    unsigned char hid;      /* the HID usage: 0x04 'a' .. 0x1D 'z', 0x1E '1' .. 0x27 '0', 0x28 Enter,
                               0x2C space, 0x4F-0x52 right left down up, 0xE0-0xE7 Ctrl Shift Alt GUI */
    unsigned char down;     /* 1 pressed, 0 released */
    unsigned char mods;     /* FK_MOD_* after this event */
    unsigned char pad;
} fk_keyev_t;
int fk_key_event(fk_keyev_t *e);   /* 1 and *e, or 0 when none is waiting */

/* ---- graphics ----
 * Modes: 320x240 at 8 bits a pixel (256 colours) or 16 (BGR555: 5 bits each of
 * red, green, blue from bit 0, no palette), each pixel 2x2 on the 640x480
 * screen; 640x480 at 1, 2, 4 or 8 bits (2, 4, 16 or 256 colours); 800x600 at
 * 1, 2 or 4. The buffer: rows of `pitch` bytes; in a byte the leftmost pixel
 * is in the high bits. In SRAM when it fits, else PSRAM (info.psram): there,
 * redrawing all of a big screen every frame can leave rows black for a frame
 * (the fk_gfx_* calls pace themselves; a program writing the buffer itself
 * calls fk_gfx_pace()). The screen goes back to text when the program ends.
 * A colour is a palette index (BGR555 at 16 bits). */
typedef struct {
    void *fb;               /* the buffer drawn on */
    int w, h, bpp, pitch;
    int psram, doubled;
} fk_gfx_info_t;
void *fk_gfx_open(int w, int h, int bpp);   /* the buffer, or NULL: no such mode, or no memory */
void fk_gfx_close(void);           /* back to text */
int fk_gfx_info(fk_gfx_info_t *i); /* 1 in graphics, 0 in text */
void *fk_gfx_double(void);         /* a second buffer: draw there, then fk_gfx_flip(); NULL: no memory */
void *fk_gfx_flip(void);           /* show what was drawn at the next frame; the buffer to draw on now */
void *fk_gfx_buffer(void);         /* the buffer to draw on */
void fk_gfx_palette(int index, unsigned rgb);   /* 0xRRGGBB */
unsigned fk_gfx_palette_get(int index);
void fk_gfx_vsync(void);           /* until the next frame begins */
unsigned fk_frame_count(void);
/* drawing, clipped to the screen */
void fk_gfx_clear(int c);
void fk_gfx_pixel(int x, int y, int c);
int fk_gfx_get(int x, int y);      /* -1 off the screen */
void fk_gfx_line(int x0, int y0, int x1, int y1, int c);
void fk_gfx_rect(int x, int y, int w, int h, int c);
void fk_gfx_fill(int x, int y, int w, int h, int c);
void fk_gfx_circle(int cx, int cy, int r, int c);
void fk_gfx_disc(int cx, int cy, int r, int c);
/* a picture of one byte a pixel (colour indexes; two at 16 bits), rows of pitch
 * bytes; pixels of colour `key` are left out (-1: none) */
void fk_gfx_blit(int x, int y, int w, int h, const void *src, int pitch, int key);
/* the text font (8x16) in colour fg on bg (-1: transparent); the width drawn */
int fk_gfx_text(int x, int y, const char *s, int fg, int bg);
/* a program that writes a PSRAM buffer itself calls this before each row or so:
 * it waits (at most 0.4 ms) while the scan-out is short of rows */
void fk_gfx_pace(void);
/* the old call: 320x240x8, (0, 0) back to text */
unsigned char *fk_gfx_mode(int w, int h);

/* ---- sound: 16-bit stereo frames (left first) at any rate, on the output
 * chosen (F9: the I2S DAC, PWM or HDMI); a write waits for room, so it paces a
 * program to its sound ---- */
int fk_audio_open(unsigned rate);
unsigned fk_audio_write(const short *lr, unsigned frames);
unsigned fk_audio_free(void);      /* frames that fit without waiting */
void fk_audio_close(void);
void fk_audio_volume(unsigned v);  /* 0..100 for this run (the settings' comes back) */
void fk_beep(unsigned hz, unsigned ms);   /* a square wave; returns when it has played */

/* ---- the clock (the board's DS3231, local time) ---- */
typedef struct {
    int year, mon, day, hour, min, sec;    /* 2026, 1..12, 1..31, 0..23 ... */
} fk_time_t;
int fk_rtc_get(fk_time_t *t);      /* 0, or -1 when the clock has no valid time */
int fk_rtc_set(const fk_time_t *t);

/* ---- the mouse (PS/2) and the pads (NES, USB) ---- */
#define FK_MOUSE_LEFT 1
#define FK_MOUSE_RIGHT 2
#define FK_MOUSE_MIDDLE 4
int fk_mouse(int *dx, int *dy, int *wheel, int *buttons);   /* 1 if it moved or clicked since the last call */
#define FK_PAD_UP 0x0001
#define FK_PAD_DOWN 0x0002
#define FK_PAD_LEFT 0x0004
#define FK_PAD_RIGHT 0x0008
#define FK_PAD_A 0x0010          /* the bottom face button (B on a NES pad) */
#define FK_PAD_B 0x0020
#define FK_PAD_X 0x0040
#define FK_PAD_Y 0x0080
#define FK_PAD_L1 0x0100
#define FK_PAD_R1 0x0200
#define FK_PAD_START 0x1000
#define FK_PAD_SELECT 0x2000
unsigned fk_pad(int n);            /* pad 0 or 1: the buttons held, FK_PAD_* */

/* ---- the expansion header: GPIO 31..35 (others are refused, -1) ----
 * I2C on 34 (SDA) and 35 (SCL); SPI (in software, up to some 10 MHz) on 32
 * (MISO), 34 (SCK), 35 (MOSI), with a chip select of the program's own (33 is
 * free for it); I2C and SPI share 34 and 35. A pin is the program's until it
 * ends. */
#define FK_GPIO_IN 0
#define FK_GPIO_OUT 1
#define FK_GPIO_PULLUP 2
#define FK_GPIO_PULLDOWN 3
int fk_gpio_mode(int pin, int mode);
void fk_gpio_write(int pin, int v);
int fk_gpio_read(int pin);
int fk_pwm_start(int pin, unsigned hz, unsigned duty);  /* 8 Hz..1 MHz, duty 0..1000 */
void fk_pwm_duty(int pin, unsigned duty);
void fk_pwm_stop(int pin);
int fk_i2c_open(unsigned hz);      /* 100000 or 400000, say */
int fk_i2c_write(int addr, const void *buf, unsigned n, int nostop);   /* bytes, or -1 */
int fk_i2c_read(int addr, void *buf, unsigned n, int nostop);
void fk_i2c_close(void);
int fk_spi_open(unsigned hz, int mode);   /* mode 0..3 */
int fk_spi_transfer(const void *tx, void *rx, unsigned n);   /* tx NULL: 0xFF out; rx NULL: ignored */
void fk_spi_close(void);

/* ---- the tape input (a cassette's signal, squared): the time between edges ---- */
int fk_tape_open(void);            /* 0, or -1 (no tape input) */
void fk_tape_close(void);
/* up to n pulses: each the microseconds between two edges, bit 31 the level it
 * had (1 high); the number read. 1024 are kept: read them often. */
int fk_tape_read(unsigned *pulses, int n);
int fk_tape_level(void);           /* the level now */
unsigned fk_tape_lost(void);       /* pulses lost because they were not read in time */

/* ---- the network: the ESP-01 (frank-netcard): Wi-Fi, DNS, 4 sockets ----
 * Calls wait for the module's answer (Ctrl+C still works). The firmware joins
 * the Wi-Fi of the settings at boot; sockets a program opens close when it ends. */
typedef struct {
    int ready, online;      /* the module answers; joined to a network */
    char ssid[33], ip[16];
    int rssi;               /* dBm */
} fk_net_t;
int fk_net_status(fk_net_t *n);    /* 1 when online */
int fk_wifi_scan(char *out, int cap);   /* "ssid,rssi,encryption,channel\n" lines; 0 or -1 */
int fk_wifi_join(const char *ssid, const char *pass);
int fk_wifi_quit(void);
int fk_dns(const char *host, char *ip);  /* ip: 16 bytes */
#define FK_TCP 0
#define FK_TLS 1                    /* no certificate check: the module has no room for one */
#define FK_UDP 2
int fk_sock_open(int type, const char *host, int port);   /* the socket (0..3), or -1 */
int fk_sock_send(int s, const void *buf, int n);          /* bytes sent, or -1 */
int fk_sock_recv(int s, void *buf, int n);                /* bytes now, 0 none yet, -1 closed */
int fk_sock_close(int s);
const char *fk_net_error(void);    /* the module's last error: "CONNECT_FAILED", "DNS_FAILED"... */
/* http:// or https:// into buf (headers, then the body moved to the start):
 * the body's length, the status (200...) in *status; -1 */
int fk_http_get(const char *url, void *buf, int cap, int *status);

/* the clock from the internet (SNTP), in the settings' time zone ([time]
 * zone, the shell's tz): 0, or -1 (offline, no answer) */
int fk_time_sync(void);

/* ---- raster effects on the screen (PicoMite V8's FRAMEBUFFER WARPH, WARPV,
 * AFFINE, SPAN). src: a picture in the screen's format (rows of pitch
 * bytes). A source pixel equal to key is left out (-1: none); wrap: off the
 * source's edge comes back from the other side (else left out). ---- */
/* every screen row y from the source's row sy[y] (NULL: y; -1: left as it
 * is; the source may have more rows than the screen), moved across by dx[y]
 * (NULL: 0), wrapping round: a road, parallax */
void fk_gfx_warp_h(const void *src, int pitch, const short *dx, const short *sy, int key);
/* every column x moved down by dy[x], wrapping round: water, a flag */
void fk_gfx_warp_v(const void *src, int pitch, const short *dy, int key);
/* screen (x, y) shows source (m[0]x + m[1]y + m[2], m[3]x + m[4]y + m[5]),
 * 16.16 fixed point: turned, zoomed, sheared */
void fk_gfx_affine(const void *src, int sw, int sh, int pitch, const int m[6], int key, int wrap);
/* the source turned deg degrees about its (sx, sy), zoomed per mille, that
 * point at the screen's (cx, cy) */
void fk_gfx_rotozoom(const void *src, int sw, int sh, int pitch, int sx, int sy, int deg, int zoom, int cx, int cy,
                     int key, int wrap);
/* n rows from y0, each from 6 ints in rows[]: x0, x1 (x1 not drawn), u, v,
 * du, dv (16.16 source coordinates and their step a pixel): a floor in
 * perspective, a window of any shape */
void fk_gfx_span(const void *src, int sw, int sh, int pitch, int y0, int n, const int *rows, int key, int wrap);

/* ---- pictures: PNG, JPEG (progressive too), BMP, GIF, TGA ---- */
/* RGB888 (3 bytes a pixel) made to fit max_w x max_h (0: as it is) in your
 * heap (free() it), its size in *w, *h; NULL: not a picture, no memory */
unsigned char *fk_image_load(const char *path, int max_w, int max_h, int *w, int *h);
/* onto the graphics screen at (x, y), made to fit max_w x max_h (0: the
 * screen); 16-bit mode as it is, else the palette's nearest colours. 0 or -1 */
int fk_image_draw(const char *path, int x, int y, int max_w, int max_h);

/* ---- music in the background: MP3, FLAC, WAV, MOD (PicoMite's PLAY MP3).
 * It decodes while the program calls the firmware, and stops when the program
 * ends; fk_audio_* and the effects below are mixed with it. ---- */
typedef struct {
    int state;                      /* 0 none, 1 playing, 2 paused, 3 ended */
    unsigned pos_ms, len_ms;        /* len_ms 0: not known (MOD) */
} fk_music_t;
int fk_music_play(const char *path);    /* 0, or -1 */
void fk_music_stop(void);               /* faded out over 5 ms */
void fk_music_pause(int on);
void fk_music_seek(int seconds);        /* from where it is: -10 back, 10 on */
void fk_music_volume(unsigned v);       /* 0..100 */
int fk_music_info(fk_music_t *m);       /* the state */

/* ---- sound effects: up to 8 at once over everything else (PicoMite's PLAY
 * MODSAMPLE with LOOP, CHANGE and STOP) ---- */
int fk_sound_load(const char *wav);     /* a WAV (any rate, 8-32 bits): its number, or -1 */
void fk_sound_free(int sound);
/* vol 0..100, pan -100 (left)..100, speed per mille (1000 as recorded, 0 too),
 * loop: again and again until stopped. The voice (0..7) or -1 */
int fk_sound_play(int sound, int vol, int pan, unsigned speed, int loop);
void fk_sound_change(int voice, int vol, int pan, unsigned speed);   /* -1, -1000, 0: kept */
void fk_sound_stop(int voice);          /* faded out over 5 ms; -1: all */
int fk_sound_playing(int voice);

/* ---- threads (PicoMite's THREAD START): fn(arg) alongside main() on a
 * stack of its own (bytes, 2 KB at least). They take turns where the program
 * waits (fk_yield, fk_sleep_ms, fk_gfx_vsync, fk_key_wait: at once; fk_key_get
 * after 10 ms) and at fk_thread_yield(); never inside a library call. ---- */
int fk_thread_start(void (*fn)(void *), void *arg, unsigned stack);   /* the thread (1..7), or -1 */
void fk_thread_yield(void);
int fk_thread_alive(int thread);
void fk_thread_join(int thread);        /* until it has ended */
void fk_thread_exit(void);              /* this thread ends (main's: the program) */
int fk_thread_self(void);               /* 0: main */

#define FK_BLACK 0
#define FK_BLUE 1
#define FK_GREEN 2
#define FK_CYAN 3
#define FK_RED 4
#define FK_MAGENTA 5
#define FK_BROWN 6
#define FK_GREY 7
#define FK_DARKGREY 8
#define FK_LIGHTBLUE 9
#define FK_LIGHTGREEN 10
#define FK_LIGHTCYAN 11
#define FK_LIGHTRED 12
#define FK_PINK 13
#define FK_YELLOW 14
#define FK_WHITE 15
#define FK_ATTR(fg, bg) ((bg) << 4 | (fg))
#ifdef __cplusplus
}
#endif
#endif
