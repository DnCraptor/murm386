/*
 * frank-dev — MicroPython's files: open() over the board's C library (files
 * on the card, relative to the program's directory), and what import needs
 * (a module's source read, a name found as a file or a package).
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

#include "py/builtin.h"
#include "py/lexer.h"
#include "py/mperrno.h"
#include "py/reader.h"
#include "py/runtime.h"
#include "py/stream.h"

typedef struct {
    mp_obj_base_t base;
    FILE *f;
} frank_file_t;

static const mp_obj_type_t frank_textio_type, frank_fileio_type;

static frank_file_t *open_file(const mp_obj_t self) {
    frank_file_t *o = MP_OBJ_TO_PTR(self);
    if (!o->f) mp_raise_ValueError(MP_ERROR_TEXT("I/O operation on closed file"));
    return o;
}

static mp_uint_t file_read(mp_obj_t self, void *buf, mp_uint_t size, int *err) {
    frank_file_t *o = MP_OBJ_TO_PTR(self);
    if (!o->f) {
        *err = MP_EBADF;
        return MP_STREAM_ERROR;
    }
    return (mp_uint_t)fread(buf, 1, size, o->f);
}

static mp_uint_t file_write(mp_obj_t self, const void *buf, mp_uint_t size, int *err) {
    frank_file_t *o = MP_OBJ_TO_PTR(self);
    if (!o->f) {
        *err = MP_EBADF;
        return MP_STREAM_ERROR;
    }
    const size_t n = fwrite(buf, 1, size, o->f);
    if (n == 0 && size) {
        *err = MP_EIO;
        return MP_STREAM_ERROR;
    }
    return (mp_uint_t)n;
}

static mp_uint_t file_ioctl(mp_obj_t self, mp_uint_t request, uintptr_t arg, int *err) {
    frank_file_t *o = MP_OBJ_TO_PTR(self);
    switch (request) {
        case MP_STREAM_FLUSH:
            if (o->f) fflush(o->f);
            return 0;
        case MP_STREAM_CLOSE:
            if (o->f) fclose(o->f);
            o->f = NULL;
            return 0;
        case MP_STREAM_SEEK: {
            if (!o->f) break;
            struct mp_stream_seek_t *s = (struct mp_stream_seek_t *)arg;
            if (fseek(o->f, (long)s->offset, s->whence)) break;
            s->offset = ftell(o->f);
            return 0;
        }
        default: break;
    }
    *err = MP_EINVAL;
    return MP_STREAM_ERROR;
}

static void file_print(const mp_print_t *print, mp_obj_t self, mp_print_kind_t kind) {
    (void)kind;
    mp_printf(print, "<io.%s %p>", mp_obj_get_type_str(self), MP_OBJ_TO_PTR(self));
}

static const mp_rom_map_elem_t file_locals_table[] = {
    {MP_ROM_QSTR(MP_QSTR_read), MP_ROM_PTR(&mp_stream_read_obj)},
    {MP_ROM_QSTR(MP_QSTR_readinto), MP_ROM_PTR(&mp_stream_readinto_obj)},
    {MP_ROM_QSTR(MP_QSTR_readline), MP_ROM_PTR(&mp_stream_unbuffered_readline_obj)},
    {MP_ROM_QSTR(MP_QSTR_readlines), MP_ROM_PTR(&mp_stream_unbuffered_readlines_obj)},
    {MP_ROM_QSTR(MP_QSTR_write), MP_ROM_PTR(&mp_stream_write_obj)},
    {MP_ROM_QSTR(MP_QSTR_seek), MP_ROM_PTR(&mp_stream_seek_obj)},
    {MP_ROM_QSTR(MP_QSTR_tell), MP_ROM_PTR(&mp_stream_tell_obj)},
    {MP_ROM_QSTR(MP_QSTR_flush), MP_ROM_PTR(&mp_stream_flush_obj)},
    {MP_ROM_QSTR(MP_QSTR_close), MP_ROM_PTR(&mp_stream_close_obj)},
    {MP_ROM_QSTR(MP_QSTR___del__), MP_ROM_PTR(&mp_stream_close_obj)},
    {MP_ROM_QSTR(MP_QSTR___enter__), MP_ROM_PTR(&mp_identity_obj)},
    {MP_ROM_QSTR(MP_QSTR___exit__), MP_ROM_PTR(&mp_stream___exit___obj)},
};
static MP_DEFINE_CONST_DICT(file_locals_dict, file_locals_table);

static const mp_stream_p_t fileio_stream_p = {
    .read = file_read,
    .write = file_write,
    .ioctl = file_ioctl,
};
static const mp_stream_p_t textio_stream_p = {
    .read = file_read,
    .write = file_write,
    .ioctl = file_ioctl,
    .is_text = true,
};

static MP_DEFINE_CONST_OBJ_TYPE(frank_fileio_type, MP_QSTR_FileIO, MP_TYPE_FLAG_ITER_IS_STREAM, print, file_print,
                                protocol, &fileio_stream_p, locals_dict, &file_locals_dict);
static MP_DEFINE_CONST_OBJ_TYPE(frank_textio_type, MP_QSTR_TextIOWrapper, MP_TYPE_FLAG_ITER_IS_STREAM, print,
                                file_print, protocol, &textio_stream_p, locals_dict, &file_locals_dict);

/* open(name, mode="r"): r w a x, + and b */
static mp_obj_t frank_open(size_t n_args, const mp_obj_t *args, mp_map_t *kw) {
    enum { ARG_file, ARG_mode };
    static const mp_arg_t allowed[] = {
        {MP_QSTR_file, MP_ARG_OBJ | MP_ARG_REQUIRED, {.u_rom_obj = MP_ROM_NONE}},
        {MP_QSTR_mode, MP_ARG_OBJ, {.u_rom_obj = MP_ROM_QSTR(MP_QSTR_r)}},
        {MP_QSTR_buffering, MP_ARG_INT, {.u_int = -1}},
        {MP_QSTR_encoding, MP_ARG_OBJ, {.u_rom_obj = MP_ROM_NONE}},
    };
    mp_arg_val_t a[MP_ARRAY_SIZE(allowed)];
    mp_arg_parse_all(n_args, args, kw, MP_ARRAY_SIZE(allowed), allowed, a);
    const char *name = mp_obj_str_get_str(a[ARG_file].u_obj);
    const char *mode = mp_obj_str_get_str(a[ARG_mode].u_obj);
    char m[4] = "r";
    bool bin = strchr(mode, 'b') != NULL, plus = strchr(mode, '+') != NULL;
    if (strchr(mode, 'w')) m[0] = 'w';
    else if (strchr(mode, 'a')) m[0] = 'a';
    else if (strchr(mode, 'x')) {
        struct stat st;
        if (stat(name, &st) == 0) mp_raise_OSError(MP_EEXIST);
        m[0] = 'w';
    }
    int k = 1;
    if (plus) m[k++] = '+';
    m[k++] = 'b';
    m[k] = 0;
    FILE *f = fopen(name, m);
    if (!f) mp_raise_OSError(MP_ENOENT);
    frank_file_t *o = mp_obj_malloc_with_finaliser(frank_file_t, bin ? &frank_fileio_type : &frank_textio_type);
    o->f = f;
    return MP_OBJ_FROM_PTR(o);
}
MP_DEFINE_CONST_FUN_OBJ_KW(frank_open_obj, 1, frank_open);

/* ---- import ---- */

mp_import_stat_t mp_import_stat(const char *path) {
    struct stat st;
    if (stat(path, &st) == 0) return S_ISDIR(st.st_mode) ? MP_IMPORT_STAT_DIR : MP_IMPORT_STAT_FILE;
    return MP_IMPORT_STAT_NO_EXIST;
}

typedef struct {
    FILE *f;
    unsigned char buf[256];
    size_t len, pos;
} reader_file_t;

static mp_uint_t reader_byte(void *data) {
    reader_file_t *r = data;
    if (r->pos == r->len) {
        r->len = fread(r->buf, 1, sizeof r->buf, r->f);
        r->pos = 0;
        if (!r->len) return MP_READER_EOF;
    }
    return r->buf[r->pos++];
}

static void reader_close(void *data) {
    reader_file_t *r = data;
    fclose(r->f);
    m_del_obj(reader_file_t, r);
}

void mp_reader_new_file(mp_reader_t *reader, qstr filename) {
    FILE *f = fopen(qstr_str(filename), "rb");
    if (!f) mp_raise_OSError(MP_ENOENT);
    reader_file_t *r = m_new_obj(reader_file_t);
    r->f = f, r->len = r->pos = 0;
    reader->data = r;
    reader->readbyte = reader_byte;
    reader->close = reader_close;
}

mp_lexer_t *mp_lexer_new_from_file(qstr filename) {
    mp_reader_t reader;
    mp_reader_new_file(&reader, filename);
    return mp_lexer_new(filename, reader);
}
