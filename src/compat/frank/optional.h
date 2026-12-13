/* Optional Frank services which are not available on the DOS backend.
 * Signatures follow frank-dev src/cc/include/fk.h. These entry points
 * resolve mandatory ELF imports, but never claim that a missing device,
 * decoder or scheduler has been initialized. No firmware GPIO is touched.
 * Included privately by exports.c, RP2350 only.
 */
#ifndef MURM_FRANK_OPTIONAL_H
#define MURM_FRANK_OPTIONAL_H

static int frank_unavailable(void)
{
    int *app_errno = (int *)frank_stdio_lookup("errno");
    if (app_errno) *app_errno = 38; /* Frank ENOSYS, not newlib's value. */
    return -1;
}

/* Expansion header: Frank's GPIO numbering is not the Murmulator pinout. */
static int opt_gpio_mode(int pin, int mode)
{ (void)pin; (void)mode; return frank_unavailable(); }
static void opt_gpio_write(int pin, int value)
{ (void)pin; (void)value; (void)frank_unavailable(); }
static int opt_gpio_read(int pin)
{ (void)pin; return frank_unavailable(); }
static int opt_pwm_start(int pin, unsigned hz, unsigned duty)
{ (void)pin; (void)hz; (void)duty; return frank_unavailable(); }
static void opt_pwm_duty(int pin, unsigned duty)
{ (void)pin; (void)duty; (void)frank_unavailable(); }
static void opt_pwm_stop(int pin)
{ (void)pin; }
static int opt_i2c_open(unsigned hz)
{ (void)hz; return frank_unavailable(); }
static int opt_i2c_write(int addr, const void *buf, unsigned n, int nostop)
{ (void)addr; (void)buf; (void)n; (void)nostop; return frank_unavailable(); }
static int opt_i2c_read(int addr, void *buf, unsigned n, int nostop)
{ (void)addr; (void)buf; (void)n; (void)nostop; return frank_unavailable(); }
static void opt_i2c_close(void) {}
static int opt_spi_open(unsigned hz, int mode)
{ (void)hz; (void)mode; return frank_unavailable(); }
static int opt_spi_transfer(const void *tx, void *rx, unsigned n)
{ (void)tx; (void)rx; (void)n; return frank_unavailable(); }
static void opt_spi_close(void) {}

/* Match upstream's no-tape implementation: no edges, no lost pulses. */
static int opt_tape_open(void) { return frank_unavailable(); }
static void opt_tape_close(void) {}
static int opt_tape_read(unsigned *pulses, int n)
{ (void)pulses; (void)n; frank_yield(); return 0; }
static int opt_tape_level(void) { return 0; }
static unsigned opt_tape_lost(void) { return 0; }

/* No ESP-01 backend. Status is a valid, disconnected state. */
typedef struct {
    int ready, online;
    char ssid[33], ip[16];
    int rssi;
} FrankOptionalNet;
_Static_assert(sizeof(FrankOptionalNet) == 64 &&
               offsetof(FrankOptionalNet, rssi) == 60, "Frank net ABI");
static int opt_net_status(FrankOptionalNet *out)
{ if (out) memset(out, 0, sizeof *out); return 0; }
static int opt_wifi_scan(char *out, int cap)
{ if (out && cap > 0) out[0] = '\0'; return frank_unavailable(); }
static int opt_wifi_join(const char *ssid, const char *pass)
{ (void)ssid; (void)pass; return frank_unavailable(); }
static int opt_wifi_quit(void) { return frank_unavailable(); }
static int opt_dns(const char *host, char *ip)
{ (void)host; if (ip) ip[0] = '\0'; return frank_unavailable(); }
static int opt_sock_open(int type, const char *host, int port)
{ (void)type; (void)host; (void)port; return frank_unavailable(); }
static int opt_sock_send(int socket, const void *buf, int n)
{ (void)socket; (void)buf; (void)n; return frank_unavailable(); }
static int opt_sock_recv(int socket, void *buf, int n)
{ (void)socket; (void)buf; (void)n; return frank_unavailable(); }
static int opt_sock_close(int socket)
{ (void)socket; return frank_unavailable(); }
static const char *opt_net_error(void) { return "NOT_SUPPORTED"; }
static int opt_http_get(const char *url, void *buf, int cap, int *status)
{ (void)url; (void)buf; (void)cap; if (status) *status = 0; return frank_unavailable(); }
static int opt_time_sync(void) { return frank_unavailable(); }

/* Image/music decoders and sample mixing are separate from the working
 * framebuffer and PCM ABI. Do not acquire the SB16 lease on failed opens. */
static unsigned char *opt_image_load(const char *path, int max_w, int max_h,
                                     int *w, int *h)
{
    (void)path; (void)max_w; (void)max_h;
    if (w) *w = 0;
    if (h) *h = 0;
    (void)frank_unavailable();
    return NULL;
}
static int opt_image_draw(const char *path, int x, int y, int max_w, int max_h)
{ (void)path; (void)x; (void)y; (void)max_w; (void)max_h; return frank_unavailable(); }
typedef struct { int state; unsigned pos_ms, len_ms; } FrankOptionalMusic;
_Static_assert(sizeof(FrankOptionalMusic) == 12, "Frank music ABI");
static int opt_music_play(const char *path)
{ (void)path; return frank_unavailable(); }
static void opt_music_stop(void) {}
static void opt_music_pause(int on) { (void)on; }
static void opt_music_seek(int seconds) { (void)seconds; }
static void opt_music_volume(unsigned v) { (void)v; }
static int opt_music_info(FrankOptionalMusic *out)
{ if (out) *out = (FrankOptionalMusic){0}; return 0; }
static int opt_sound_load(const char *wav)
{ (void)wav; return frank_unavailable(); }
static void opt_sound_free(int sound) { (void)sound; }
static int opt_sound_play(int sound, int vol, int pan, unsigned speed, int loop)
{ (void)sound; (void)vol; (void)pan; (void)speed; (void)loop; return frank_unavailable(); }
static void opt_sound_change(int voice, int vol, int pan, unsigned speed)
{ (void)voice; (void)vol; (void)pan; (void)speed; }
static void opt_sound_stop(int voice) { (void)voice; }
static int opt_sound_playing(int voice) { (void)voice; return 0; }

/* Main is thread zero; no worker stacks or scheduler are allocated. */
static int opt_thread_start(void (*fn)(void *), void *arg, unsigned stack)
{ (void)fn; (void)arg; (void)stack; return frank_unavailable(); }
static int frank_thread_self(void) { return 0; }
static int frank_thread_alive(int thread) { return thread == 0; }
static void frank_thread_join(int thread) { (void)thread; }
static void frank_thread_exit(void) { arm_elf_process_exit(0); }

/* The ELF resolver may use these entries. fk_sym() intentionally does not
 * advertise them: a dynamic capability probe must still report absence.
 * Keep actual implementations ahead of this fallback table. */
#define OPT(n) {"fk_" #n, (void *)opt_##n}
static const struct { const char *name; void *addr; } optional_exports[] = {
    OPT(gpio_mode), OPT(gpio_write), OPT(gpio_read),
    OPT(pwm_start), OPT(pwm_duty), OPT(pwm_stop),
    OPT(i2c_open), OPT(i2c_write), OPT(i2c_read), OPT(i2c_close),
    OPT(spi_open), OPT(spi_transfer), OPT(spi_close),
    OPT(tape_open), OPT(tape_close), OPT(tape_read), OPT(tape_level), OPT(tape_lost),
    OPT(net_status), OPT(wifi_scan), OPT(wifi_join), OPT(wifi_quit), OPT(dns),
    OPT(sock_open), OPT(sock_send), OPT(sock_recv), OPT(sock_close),
    OPT(net_error), OPT(http_get), OPT(time_sync),
    OPT(image_load), OPT(image_draw),
    OPT(music_play), OPT(music_stop), OPT(music_pause), OPT(music_seek),
    OPT(music_volume), OPT(music_info),
    OPT(sound_load), OPT(sound_free), OPT(sound_play), OPT(sound_change),
    OPT(sound_stop), OPT(sound_playing), OPT(thread_start),
};
#undef OPT
static uintptr_t frank_optional_lookup(const char *name)
{
    if (name) for (size_t i = 0; i < sizeof optional_exports / sizeof optional_exports[0]; ++i)
        if (!strcmp(name, optional_exports[i].name))
            return (uintptr_t)optional_exports[i].addr;
    return 0;
}
#endif
