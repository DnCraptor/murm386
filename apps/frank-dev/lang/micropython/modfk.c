/*
 * frank-dev — MicroPython's fk module: the board's API (<fk.h>, docs/api.md)
 * as Lua has it, fk.gfx.line(...), fk.text.put(...), fk.beep(...).
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * The plain functions (ints and strings in, an int or a string out) come
 * from lang/common/fkapi.py's table (modfk_gen.h, made at the build); the
 * ones with structures or buffers are here.
 */
#include <string.h>

#include <fk.h>

#include "py/binary.h"
#include "py/objarray.h"
#include "py/objstr.h"
#include "py/runtime.h"

/* a buffer argument: bytes, bytearray, memoryview, array */
static const void *fkb_buf(mp_obj_t o) {
    mp_buffer_info_t b;
    mp_get_buffer_raise(o, &b, MP_BUFFER_READ);
    return b.buf;
}

#include "modfk_gen.h"

static mp_obj_t tuple(size_t n, const mp_int_t *v) {
    mp_obj_t t[8];
    for (size_t i = 0; i < n; i++) t[i] = mp_obj_new_int(v[i]);
    return mp_obj_new_tuple(n, t);
}

/* ---- keys, mouse ---- */

static mp_obj_t key_tuple(const fk_key_t *k) {
    mp_obj_t t[4];
    t[0] = mp_obj_new_int_from_uint(k->code);
    if (k->code < 0x110000 && k->code >= 32) {
        char u[5];
        const unsigned c = k->code;
        int n = 0;
        if (c < 0x80) u[n++] = (char)c;
        else if (c < 0x800) u[n++] = (char)(0xC0 | c >> 6), u[n++] = (char)(0x80 | (c & 0x3F));
        else u[n++] = (char)(0xE0 | c >> 12), u[n++] = (char)(0x80 | ((c >> 6) & 0x3F)), u[n++] = (char)(0x80 | (c & 0x3F));
        t[1] = mp_obj_new_str(u, n);
    } else {
        t[1] = mp_const_none;
    }
    t[2] = MP_OBJ_NEW_SMALL_INT(k->mods);
    t[3] = MP_OBJ_NEW_SMALL_INT(k->hid);
    return mp_obj_new_tuple(4, t);
}

/* fk.key(): (code, char, mods, hid) or None */
static mp_obj_t fk_py_key(void) {
    fk_key_t k;
    return fk_key_get(&k) ? key_tuple(&k) : mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_0(fk_py_key_obj, fk_py_key);

static mp_obj_t fk_py_key_wait(void) {
    fk_key_t k;
    fk_key_wait(&k);
    return key_tuple(&k);
}
static MP_DEFINE_CONST_FUN_OBJ_0(fk_py_key_wait_obj, fk_py_key_wait);

/* fk.key_event(): (hid, down, mods) or None */
static mp_obj_t fk_py_key_event(void) {
    fk_keyev_t e;
    if (!fk_key_event(&e)) return mp_const_none;
    const mp_int_t v[3] = {e.hid, e.down, e.mods};
    return tuple(3, v);
}
static MP_DEFINE_CONST_FUN_OBJ_0(fk_py_key_event_obj, fk_py_key_event);

/* fk.mouse(): (dx, dy, wheel, buttons) or None when it did nothing */
static mp_obj_t fk_py_mouse(void) {
    int dx, dy, w, b;
    if (!fk_mouse(&dx, &dy, &w, &b)) return mp_const_none;
    const mp_int_t v[4] = {dx, dy, w, b};
    return tuple(4, v);
}
static MP_DEFINE_CONST_FUN_OBJ_0(fk_py_mouse_obj, fk_py_mouse);

/* ---- gfx ---- */

/* fk.gfx.info(): (w, h, bpp, pitch, psram, doubled) or None in text */
static mp_obj_t fk_py_gfx_info(void) {
    fk_gfx_info_t i;
    if (!fk_gfx_info(&i)) return mp_const_none;
    const mp_int_t v[6] = {i.w, i.h, i.bpp, i.pitch, i.psram, i.doubled};
    return tuple(6, v);
}
static MP_DEFINE_CONST_FUN_OBJ_0(fk_py_gfx_info_obj, fk_py_gfx_info);

/* fk.gfx.fb(): the buffer drawn on, as a memoryview of bytes (framebuf.FrameBuffer can draw on it) */
static mp_obj_t fk_py_gfx_fb(void) {
    fk_gfx_info_t i;
    if (!fk_gfx_info(&i)) return mp_const_none;
    void *b = fk_gfx_buffer();
    return mp_obj_new_memoryview('B' | MP_OBJ_ARRAY_TYPECODE_FLAG_RW, (size_t)(i.pitch * i.h), b);
}
static MP_DEFINE_CONST_FUN_OBJ_0(fk_py_gfx_fb_obj, fk_py_gfx_fb);

/* ---- the clock, music ---- */

static mp_obj_t fk_py_rtc_get(void) {
    fk_time_t t;
    if (fk_rtc_get(&t)) return mp_const_none;
    const mp_int_t v[6] = {t.year, t.mon, t.day, t.hour, t.min, t.sec};
    return tuple(6, v);
}
static MP_DEFINE_CONST_FUN_OBJ_0(fk_py_rtc_get_obj, fk_py_rtc_get);

static mp_obj_t fk_py_rtc_set(mp_obj_t t_in) {
    size_t n;
    mp_obj_t *it;
    mp_obj_get_array(t_in, &n, &it);
    if (n < 6) mp_raise_ValueError(MP_ERROR_TEXT("(year, mon, day, hour, min, sec)"));
    fk_time_t t = {(int)mp_obj_get_int(it[0]), (int)mp_obj_get_int(it[1]), (int)mp_obj_get_int(it[2]),
                   (int)mp_obj_get_int(it[3]), (int)mp_obj_get_int(it[4]), (int)mp_obj_get_int(it[5])};
    return mp_obj_new_int(fk_rtc_set(&t));
}
static MP_DEFINE_CONST_FUN_OBJ_1(fk_py_rtc_set_obj, fk_py_rtc_set);

static mp_obj_t fk_py_music_info(void) {
    fk_music_t m;
    fk_music_info(&m);
    const mp_int_t v[3] = {m.state, (mp_int_t)m.pos_ms, (mp_int_t)m.len_ms};
    return tuple(3, v);
}
static MP_DEFINE_CONST_FUN_OBJ_0(fk_py_music_info_obj, fk_py_music_info);

/* fk.audio.write(frames): 16-bit stereo frames (bytes, array('h')); the frames written */
static mp_obj_t fk_py_audio_write(mp_obj_t buf) {
    mp_buffer_info_t b;
    mp_get_buffer_raise(buf, &b, MP_BUFFER_READ);
    return mp_obj_new_int_from_uint(fk_audio_write(b.buf, (unsigned)(b.len / 4)));
}
static MP_DEFINE_CONST_FUN_OBJ_1(fk_py_audio_write_obj, fk_py_audio_write);

/* ---- the network ---- */

static mp_obj_t fk_py_net_status(void) {
    fk_net_t n;
    const int on = fk_net_status(&n);
    mp_obj_t t[5] = {mp_obj_new_bool(n.ready), mp_obj_new_bool(on), mp_obj_new_str(n.ssid, strlen(n.ssid)),
                     mp_obj_new_str(n.ip, strlen(n.ip)), mp_obj_new_int(n.rssi)};
    return mp_obj_new_tuple(5, t);
}
static MP_DEFINE_CONST_FUN_OBJ_0(fk_py_net_status_obj, fk_py_net_status);

static mp_obj_t fk_py_wifi_scan(void) {
    vstr_t v;
    vstr_init_len(&v, 2048);
    if (fk_wifi_scan(v.buf, 2048)) {
        vstr_clear(&v);
        return mp_const_none;
    }
    v.len = strlen(v.buf);
    return mp_obj_new_str_from_vstr(&v);
}
static MP_DEFINE_CONST_FUN_OBJ_0(fk_py_wifi_scan_obj, fk_py_wifi_scan);

static mp_obj_t fk_py_dns(mp_obj_t host) {
    char ip[16];
    if (fk_dns(mp_obj_str_get_str(host), ip)) return mp_const_none;
    return mp_obj_new_str(ip, strlen(ip));
}
static MP_DEFINE_CONST_FUN_OBJ_1(fk_py_dns_obj, fk_py_dns);

/* fk.net.sock_recv(s, n): bytes (b"" when none came), None when closed */
static mp_obj_t fk_py_sock_recv(mp_obj_t s, mp_obj_t n_in) {
    const mp_int_t n = mp_obj_get_int(n_in);
    vstr_t v;
    vstr_init_len(&v, n);
    const int r = fk_sock_recv((int)mp_obj_get_int(s), v.buf, (int)n);
    if (r < 0) {
        vstr_clear(&v);
        return mp_const_none;
    }
    v.len = (size_t)r;
    return mp_obj_new_bytes_from_vstr(&v);
}
static MP_DEFINE_CONST_FUN_OBJ_2(fk_py_sock_recv_obj, fk_py_sock_recv);

/* fk.net.http_get(url, cap=65536): (status, bytes) or None */
static mp_obj_t fk_py_http_get(size_t n_args, const mp_obj_t *a) {
    const mp_int_t cap = n_args > 1 ? mp_obj_get_int(a[1]) : 65536;
    vstr_t v;
    vstr_init_len(&v, cap);
    int status = 0;
    const int r = fk_http_get(mp_obj_str_get_str(a[0]), v.buf, (int)cap, &status);
    if (r < 0) {
        vstr_clear(&v);
        return mp_const_none;
    }
    v.len = (size_t)r;
    mp_obj_t t[2] = {mp_obj_new_int(status), mp_obj_new_bytes_from_vstr(&v)};
    return mp_obj_new_tuple(2, t);
}
static MP_DEFINE_CONST_FUN_OBJ_VAR_BETWEEN(fk_py_http_get_obj, 1, 2, fk_py_http_get);

/* ---- the modules ---- */

#define SUB(g, ...)                                                                         \
    static const mp_rom_map_elem_t fk_##g##_table[] = {                                     \
        {MP_ROM_QSTR(MP_QSTR___name__), MP_ROM_QSTR(MP_QSTR_##g)}, __VA_ARGS__};            \
    static MP_DEFINE_CONST_DICT(fk_##g##_dict, fk_##g##_table);                             \
    static const mp_obj_module_t fk_##g##_module = {.base = {&mp_type_module}, .globals = (mp_obj_dict_t *)&fk_##g##_dict};

SUB(text, FKG_TEXT)
SUB(gfx, FKG_GFX{MP_ROM_QSTR(MP_QSTR_info), MP_ROM_PTR(&fk_py_gfx_info_obj)},
    {MP_ROM_QSTR(MP_QSTR_fb), MP_ROM_PTR(&fk_py_gfx_fb_obj)})
SUB(audio, FKG_AUDIO{MP_ROM_QSTR(MP_QSTR_write), MP_ROM_PTR(&fk_py_audio_write_obj)})
SUB(music, FKG_MUSIC{MP_ROM_QSTR(MP_QSTR_info), MP_ROM_PTR(&fk_py_music_info_obj)})
SUB(sound, FKG_SOUND)
SUB(gpio, FKG_GPIO)
SUB(pwm, FKG_PWM)
SUB(i2c, FKG_I2C)
SUB(spi, FKG_SPI)
SUB(tape, FKG_TAPE)
SUB(image, FKG_IMAGE)
SUB(rtc, {MP_ROM_QSTR(MP_QSTR_get), MP_ROM_PTR(&fk_py_rtc_get_obj)},
    {MP_ROM_QSTR(MP_QSTR_set), MP_ROM_PTR(&fk_py_rtc_set_obj)})
SUB(net, FKG_NET{MP_ROM_QSTR(MP_QSTR_status), MP_ROM_PTR(&fk_py_net_status_obj)},
    {MP_ROM_QSTR(MP_QSTR_wifi_scan), MP_ROM_PTR(&fk_py_wifi_scan_obj)},
    {MP_ROM_QSTR(MP_QSTR_dns), MP_ROM_PTR(&fk_py_dns_obj)},
    {MP_ROM_QSTR(MP_QSTR_sock_recv), MP_ROM_PTR(&fk_py_sock_recv_obj)},
    {MP_ROM_QSTR(MP_QSTR_http_get), MP_ROM_PTR(&fk_py_http_get_obj)})

static const mp_rom_map_elem_t fk_globals_table[] = {
    {MP_ROM_QSTR(MP_QSTR___name__), MP_ROM_QSTR(MP_QSTR_fk)},
    FKG_TOP FKG_CONST
    {MP_ROM_QSTR(MP_QSTR_key), MP_ROM_PTR(&fk_py_key_obj)},
    {MP_ROM_QSTR(MP_QSTR_key_wait), MP_ROM_PTR(&fk_py_key_wait_obj)},
    {MP_ROM_QSTR(MP_QSTR_key_event), MP_ROM_PTR(&fk_py_key_event_obj)},
    {MP_ROM_QSTR(MP_QSTR_mouse), MP_ROM_PTR(&fk_py_mouse_obj)},
    {MP_ROM_QSTR(MP_QSTR_text), MP_ROM_PTR(&fk_text_module)},
    {MP_ROM_QSTR(MP_QSTR_gfx), MP_ROM_PTR(&fk_gfx_module)},
    {MP_ROM_QSTR(MP_QSTR_audio), MP_ROM_PTR(&fk_audio_module)},
    {MP_ROM_QSTR(MP_QSTR_music), MP_ROM_PTR(&fk_music_module)},
    {MP_ROM_QSTR(MP_QSTR_sound), MP_ROM_PTR(&fk_sound_module)},
    {MP_ROM_QSTR(MP_QSTR_gpio), MP_ROM_PTR(&fk_gpio_module)},
    {MP_ROM_QSTR(MP_QSTR_pwm), MP_ROM_PTR(&fk_pwm_module)},
    {MP_ROM_QSTR(MP_QSTR_i2c), MP_ROM_PTR(&fk_i2c_module)},
    {MP_ROM_QSTR(MP_QSTR_spi), MP_ROM_PTR(&fk_spi_module)},
    {MP_ROM_QSTR(MP_QSTR_tape), MP_ROM_PTR(&fk_tape_module)},
    {MP_ROM_QSTR(MP_QSTR_image), MP_ROM_PTR(&fk_image_module)},
    {MP_ROM_QSTR(MP_QSTR_rtc), MP_ROM_PTR(&fk_rtc_module)},
    {MP_ROM_QSTR(MP_QSTR_net), MP_ROM_PTR(&fk_net_module)},
};
static MP_DEFINE_CONST_DICT(fk_globals, fk_globals_table);

const mp_obj_module_t frank_fk_module = {
    .base = {&mp_type_module},
    .globals = (mp_obj_dict_t *)&fk_globals,
};
MP_REGISTER_MODULE(MP_QSTR_fk, frank_fk_module);
