/*
 * frank-dev — MicroPython's os module for the port: the card through the
 * board's C library (paths relative to the program's directory, which
 * chdir moves).
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "py/mperrno.h"
#include "py/objstr.h"
#include "py/runtime.h"

static mp_obj_t os_listdir(size_t n, const mp_obj_t *args) {
    const char *path = n ? mp_obj_str_get_str(args[0]) : ".";
    DIR *d = opendir(path);
    if (!d) mp_raise_OSError(MP_ENOENT);
    mp_obj_t list = mp_obj_new_list(0, NULL);
    struct dirent *e;
    while ((e = readdir(d)) != NULL) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
        mp_obj_list_append(list, mp_obj_new_str(e->d_name, strlen(e->d_name)));
    }
    closedir(d);
    return list;
}
static MP_DEFINE_CONST_FUN_OBJ_VAR_BETWEEN(os_listdir_obj, 0, 1, os_listdir);

/* (mode, 0, 0, 0, 0, 0, size, mtime, mtime, mtime) as CPython's */
static mp_obj_t os_stat(mp_obj_t path) {
    struct stat st;
    if (stat(mp_obj_str_get_str(path), &st)) mp_raise_OSError(MP_ENOENT);
    mp_obj_tuple_t *t = MP_OBJ_TO_PTR(mp_obj_new_tuple(10, NULL));
    t->items[0] = MP_OBJ_NEW_SMALL_INT(st.st_mode);
    for (int i = 1; i < 6; i++) t->items[i] = MP_OBJ_NEW_SMALL_INT(0);
    t->items[6] = mp_obj_new_int(st.st_size);
    for (int i = 7; i < 10; i++) t->items[i] = mp_obj_new_int_from_ll(st.st_mtime);
    return MP_OBJ_FROM_PTR(t);
}
static MP_DEFINE_CONST_FUN_OBJ_1(os_stat_obj, os_stat);

static mp_obj_t check(int r) {
    if (r) mp_raise_OSError(MP_EIO);
    return mp_const_none;
}

static mp_obj_t os_remove(mp_obj_t p) { return check(remove(mp_obj_str_get_str(p))); }
static MP_DEFINE_CONST_FUN_OBJ_1(os_remove_obj, os_remove);
static mp_obj_t os_rmdir(mp_obj_t p) { return check(rmdir(mp_obj_str_get_str(p))); }
static MP_DEFINE_CONST_FUN_OBJ_1(os_rmdir_obj, os_rmdir);
static mp_obj_t os_mkdir(mp_obj_t p) { return check(mkdir(mp_obj_str_get_str(p), 0777)); }
static MP_DEFINE_CONST_FUN_OBJ_1(os_mkdir_obj, os_mkdir);
static mp_obj_t os_rename(mp_obj_t a, mp_obj_t b) { return check(rename(mp_obj_str_get_str(a), mp_obj_str_get_str(b))); }
static MP_DEFINE_CONST_FUN_OBJ_2(os_rename_obj, os_rename);
static mp_obj_t os_chdir(mp_obj_t p) { return check(chdir(mp_obj_str_get_str(p))); }
static MP_DEFINE_CONST_FUN_OBJ_1(os_chdir_obj, os_chdir);

static mp_obj_t os_getcwd(void) {
    char buf[256];
    if (!getcwd(buf, sizeof buf)) mp_raise_OSError(MP_EIO);
    return mp_obj_new_str(buf, strlen(buf));
}
static MP_DEFINE_CONST_FUN_OBJ_0(os_getcwd_obj, os_getcwd);

static mp_obj_t os_getenv(size_t n, const mp_obj_t *args) {
    const char *v = getenv(mp_obj_str_get_str(args[0]));
    if (!v) return n > 1 ? args[1] : mp_const_none;
    return mp_obj_new_str(v, strlen(v));
}
static MP_DEFINE_CONST_FUN_OBJ_VAR_BETWEEN(os_getenv_obj, 1, 2, os_getenv);

static mp_obj_t os_urandom(mp_obj_t n_in) {
    const mp_int_t n = mp_obj_get_int(n_in);
    vstr_t v;
    vstr_init_len(&v, n);
    for (mp_int_t i = 0; i < n; i++) v.buf[i] = (char)(rand() >> 7);
    return mp_obj_new_bytes_from_vstr(&v);
}
static MP_DEFINE_CONST_FUN_OBJ_1(os_urandom_obj, os_urandom);

static const mp_rom_map_elem_t os_globals_table[] = {
    {MP_ROM_QSTR(MP_QSTR___name__), MP_ROM_QSTR(MP_QSTR_os)},
    {MP_ROM_QSTR(MP_QSTR_sep), MP_ROM_QSTR(MP_QSTR__slash_)},
    {MP_ROM_QSTR(MP_QSTR_listdir), MP_ROM_PTR(&os_listdir_obj)},
    {MP_ROM_QSTR(MP_QSTR_stat), MP_ROM_PTR(&os_stat_obj)},
    {MP_ROM_QSTR(MP_QSTR_remove), MP_ROM_PTR(&os_remove_obj)},
    {MP_ROM_QSTR(MP_QSTR_unlink), MP_ROM_PTR(&os_remove_obj)},
    {MP_ROM_QSTR(MP_QSTR_rmdir), MP_ROM_PTR(&os_rmdir_obj)},
    {MP_ROM_QSTR(MP_QSTR_mkdir), MP_ROM_PTR(&os_mkdir_obj)},
    {MP_ROM_QSTR(MP_QSTR_rename), MP_ROM_PTR(&os_rename_obj)},
    {MP_ROM_QSTR(MP_QSTR_chdir), MP_ROM_PTR(&os_chdir_obj)},
    {MP_ROM_QSTR(MP_QSTR_getcwd), MP_ROM_PTR(&os_getcwd_obj)},
    {MP_ROM_QSTR(MP_QSTR_getenv), MP_ROM_PTR(&os_getenv_obj)},
    {MP_ROM_QSTR(MP_QSTR_urandom), MP_ROM_PTR(&os_urandom_obj)},
};
static MP_DEFINE_CONST_DICT(os_globals, os_globals_table);

const mp_obj_module_t frank_os_module = {
    .base = {&mp_type_module},
    .globals = (mp_obj_dict_t *)&os_globals,
};
MP_REGISTER_MODULE(MP_QSTR_os, frank_os_module);
