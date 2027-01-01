/*
 * frank-dev — MicroPython's configuration for the port "frank": a program
 * on the card (micropython.elf), its heap in PSRAM, files on the card,
 * the board's API as the module fk.
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <stdint.h>
#include <alloca.h>

#define MICROPY_CONFIG_ROM_LEVEL (MICROPY_CONFIG_ROM_LEVEL_EXTRA_FEATURES)

/* the core */
#define MICROPY_ENABLE_GC (1)
#define MICROPY_ENABLE_COMPILER (1)
#define MICROPY_ENABLE_EXTERNAL_IMPORT (1)
#define MICROPY_FLOAT_IMPL (MICROPY_FLOAT_IMPL_DOUBLE)
#define MICROPY_LONGINT_IMPL (MICROPY_LONGINT_IMPL_MPZ)
#define MICROPY_PY_MATH_SPECIAL_FUNCTIONS (0)   /* erf, gamma: not in the firmware */
#define MICROPY_ERROR_REPORTING (MICROPY_ERROR_REPORTING_DETAILED)
#define MICROPY_STACK_CHECK (1)
#define MICROPY_STACK_CHECK_MARGIN (2048)
#define MICROPY_ALLOC_PATH_MAX (256)
#define MICROPY_USE_INTERNAL_PRINTF (0)
#define MICROPY_USE_INTERNAL_ERRNO (1)
#define MICROPY_HELPER_REPL (1)
#define MICROPY_REPL_AUTO_INDENT (1)
#define MICROPY_REPL_EMACS_KEYS (1)
#define MICROPY_KBD_EXCEPTION (1)
#define MICROPY_ENABLE_SCHEDULER (1)
#define MICROPY_MODULE_FROZEN (0)
#define MICROPY_PERSISTENT_CODE_LOAD (0)
/* @micropython.native and @micropython.viper: Thumb-2 code made at run time */
#define MICROPY_EMIT_THUMB (1)
#define MICROPY_EMIT_INLINE_THUMB (1)
#define MICROPY_MAKE_POINTER_CALLABLE(p) ((void *)((mp_uint_t)(p) | 1))

/* files: the port's own, over the board's C library (file.c) */
#define MICROPY_READER_POSIX (0)
#define MICROPY_READER_VFS (0)
#define MICROPY_VFS (0)
#define MICROPY_PY_IO (1)
#define MICROPY_PY_IO_IOBASE (1)
#define MICROPY_PY_BUILTINS_INPUT (1)
#define mp_builtin_open_obj frank_open_obj

/* sys, os, time */
#define MICROPY_PY_SYS (1)
#define MICROPY_PY_SYS_PLATFORM "frank"
#define MICROPY_PY_SYS_ARGV (1)
#define MICROPY_PY_SYS_PATH (1)
#define MICROPY_PY_SYS_EXIT (1)
#define MICROPY_PY_SYS_STDFILES (1)
#define MICROPY_PY_SYS_STDIO_BUFFER (0)
#define MICROPY_PY_OS (0)               /* modos.c is the port's */
#define MICROPY_PY_TIME (1)
#define MICROPY_PY_TIME_TIME_TIME_NS (1)
#define MICROPY_PY_TIME_GMTIME_LOCALTIME_MKTIME (1)
#define MICROPY_PY_TIME_INCLUDEFILE "lang/micropython/modtime_frank.c"
#define MICROPY_PY_RANDOM_SEED_INIT_FUNC ((uint32_t)fk_time_us())
#define MICROPY_EPOCH_IS_1970 (1)

/* not on this board, or not in a program */
#define MICROPY_PY_MACHINE (0)
#define MICROPY_PY_NETWORK (0)
#define MICROPY_PY_SOCKET (0)
#define MICROPY_PY_SSL (0)
#define MICROPY_PY_BLUETOOTH (0)
#define MICROPY_PY_THREAD (0)
#define MICROPY_PY_SELECT (0)
#define MICROPY_PY_ASYNCIO (0)
#define MICROPY_PY_ONEWIRE (0)
#define MICROPY_PY_WEBREPL (0)
#define MICROPY_PY_OS_DUPTERM (0)
#define MICROPY_PY_BTREE (0)
#define MICROPY_PY_HASHLIB (0)
#define MICROPY_PY_CRYPTOLIB (0)
#define MICROPY_PY_DEFLATE (0)
#define MICROPY_PY_FRAMEBUF (1)
#define MICROPY_PY_LWIP (0)

/* the VM looks at the board every so often: keys, Ctrl+C, the watchdog */
void frank_vm_hook(void);
#define MICROPY_VM_HOOK_COUNT (256)
#define MICROPY_VM_HOOK_INIT static unsigned vm_hook_divisor = MICROPY_VM_HOOK_COUNT;
#define MICROPY_VM_HOOK_POLL                       \
    if (--vm_hook_divisor == 0) {                  \
        vm_hook_divisor = MICROPY_VM_HOOK_COUNT;   \
        frank_vm_hook();                           \
    }
#define MICROPY_VM_HOOK_LOOP MICROPY_VM_HOOK_POLL
#define MICROPY_VM_HOOK_RETURN MICROPY_VM_HOOK_POLL
#define MICROPY_EVENT_POLL_HOOK frank_vm_hook();

#define MICROPY_HW_BOARD_NAME "FRANK"
#define MICROPY_HW_MCU_NAME "RP2350"
#define MICROPY_BANNER_NAME_AND_VERSION "MicroPython " MICROPY_VERSION_STRING " for frank-dev"

typedef long mp_off_t;
#define MP_STATE_PORT MP_STATE_VM

unsigned long long fk_time_us(void);
