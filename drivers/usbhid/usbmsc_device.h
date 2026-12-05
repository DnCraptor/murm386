#ifndef USBMSC_DEVICE_H
#define USBMSC_DEVICE_H

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

void usbmsc_device_init(void);
void usbmsc_device_task(void);
void usbmsc_device_shutdown(void);

/* Reports host eject/disconnect, or an initial enumeration timeout.
   Poll from the DEVICE service loop; the main loop treats it as Esc in the
   Disk Manager. An unmounted timeout is retried if recovery fails. */
bool usbmsc_device_host_disconnected(void);

#ifdef __cplusplus
}
#endif

#endif
