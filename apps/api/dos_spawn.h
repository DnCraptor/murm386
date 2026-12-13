#ifndef NATIVE_DOS_SPAWN_H
#define NATIVE_DOS_SPAWN_H
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
#define DOS_SPAWN_PATH_CAP 128u
/* Return 0 on success, 1 when not found, -1 on malformed/oversize data. */
int dos_getenv_copy(const char *name, char *out, size_t cap);
/* Canonicalize via DOS INT 21h/60h. No truncation. */
int dos_canonical_path(const char *path, char out[DOS_SPAWN_PATH_CAP]);
/* Current directory, then PATH; explicit paths never search PATH.
 * A bare name is tried as-is, then .COM, .EXE, .ELF. No batch files. */
int dos_find_program(const char *name, char out[DOS_SPAWN_PATH_CAP]);
typedef struct dos_spawn_result {
    uint16_t dos_error;  /* 0 when EXEC succeeds */
    uint8_t termination_type;
    uint8_t exit_code;
} dos_spawn_result;
/* Synchronous EXEC. args excludes argv[0], is NULL-terminated.
 * Return 0 if child ran and status was retrieved, -1 for local/EXEC error.
 * The caller must inspect BOTH termination_type and exit_code. */
int dos_spawnv(const char *path, const char *const args[], dos_spawn_result *result);
/* As above, with an explicit DOS environment segment (0 to inherit).
 * The caller owns the double-NUL-terminated block until EXEC returns. */
int dos_spawnv_env(const char *path, const char *const args[], uint16_t env_seg,
                   dos_spawn_result *result);
int dos_spawnvp(const char *name, const char *const args[], dos_spawn_result *result);
#ifdef __cplusplus
}
#endif
#endif
