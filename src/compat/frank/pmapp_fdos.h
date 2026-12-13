#ifndef MURM386_PMAPP_FDOS_H
#define MURM386_PMAPP_FDOS_H
#include "pmapp_image.h"

/* Called by an executing native FDOS child, with its PSP/heap owner and DOS
 * stack already installed, on privileged MSP thread mode. argv[0] names
 * the APP. This is the platform binding, not an EXEC-format dispatcher.
 * No new DOS process is created here. Non-reentrant. */
pmapp_result pmapp_fdos_run(int argc, char **argv, int *exit_code);
#endif
