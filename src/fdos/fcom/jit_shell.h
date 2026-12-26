/* The commands JITMODE and JITMEM of the native shell (docs/JIT-commands.md) */
#ifndef JIT_SHELL_H
#define JIT_SHELL_H

#ifdef __cplusplus
extern "C" {
#endif

struct jit_shell {
    void *context;
    void (*print)(void *context, const char *text);
};
/* They return the ERRORLEVEL: 0 done, 1 bad arguments or no memory, 2 this
 * firmware cannot do it. */
int jitmode_command(const struct jit_shell *shell, const char *args);
int jitmem_command(const struct jit_shell *shell, const char *args);

#ifdef __cplusplus
}
#endif

#endif
