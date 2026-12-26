/*
 * Network for DOS programs through the USB modem: a packet driver at INT 60h
 * and the commands WIFI, PING and WGET of the native shell.
 */
#ifndef NETDRV_H
#define NETDRV_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

struct CPU;

/* PSRAM for the driver's queues and state, reserved together with the modem's
 * receive ring. Without it there is no driver. */
#define NETDRV_MEMORY_SIZE (16u * 1024u)
void netdrv_set_memory(void *memory);

/* The driver has the modem: netdrv_service() is to be called with the devices */
extern volatile bool netdrv_active;
void netdrv_service(void);

/* The machine is reset */
void netdrv_reset(void);

/* The memory of a DOS process is freed, its receivers with it */
void netdrv_process_end(uint16_t psp);

struct netdrv_clock {
    uint16_t year;
    uint8_t month, day, hour, minute, second, hundredth;
};

/* What the commands need from the shell */
struct netdrv_shell {
    void *context;
    void (*print)(void *context, const char *text);
    /* Lets the devices run; true when the user wants to stop */
    bool (*wait)(void *context);
    /* Local date and time for DOS */
    bool (*set_clock)(void *context, const struct netdrv_clock *clock);
    const char *time_zone;              /* the variable TZ, or NULL */
    /* Files of DOS: a handle or a number of bytes, less than 0 after an error */
    int (*open)(void *context, const char *name, bool create);
    int (*read)(void *context, int handle, void *data, uint32_t len);
    int (*write)(void *context, int handle, const void *data, uint32_t len);
    void (*close)(void *context, int handle);
    void (*remove)(void *context, const char *name);
};
/* They return the ERRORLEVEL */
int netdrv_command(struct CPU *cpu, const struct netdrv_shell *shell, char *args);
int netdrv_ping(const struct netdrv_shell *shell, char *args);
int netdrv_download(const struct netdrv_shell *shell, char *args);

#ifdef __cplusplus
}
#endif

#endif /* NETDRV_H */
