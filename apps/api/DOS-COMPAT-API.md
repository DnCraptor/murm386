# Native DOS API v26 — FRANK Dev and PicoMite extensions

Slots 124 and 125 follow the existing append-only native API. Both typed
blocks are included by `dos-api.h`; they do not require Frank ELF imports,
PICOIMG, another CRT, or an application format conversion. The application
requests its stack in the usual `__native_ez_process_requirements` object.
Existing executable headers and slot numbers are unchanged.

```c
#include "dos-api.h"
#include "ez.h"

const native_ez_process_requirements __native_ez_process_requirements = {
    DOS_COMPAT_STACK_SIZE, 0, DOS_COMPAT_API_VERSION
};

int main(int argc, char **argv)
{
    (void)argc; (void)argv;
    const dos_frank_api *f = dos_frank();
    const struct pmapp_services *p = dos_picomite();
    if (!f || !p) return 1;
    f->fk_text_puts(0, 0, "FRANK Dev", 7);
    p->con_puts("PicoMite\r\n");
    return 0;
}
```

The stack size is a minimum for opting into these two blocks, not a global
native-stack limit. Other native applications (including those with the
usual default stack) continue with their existing runtime. The kernel
uses the existing process-owned stack and context cleanup chain; no heap
allocation for context structures and no new frame/audio buffers. PicoMite
FDOS scratch is allocated only when its accessor is first called. A NULL
accessor may also indicate allocation or current-directory resolution failure.
Both blocks are RP2350 ARM only and are callable in core0 thread mode.
They are process-scoped; do not retain pointers beyond process exit or use
from TSR/IRQ callbacks. PicoMite's audio fill callback is an exception only
in the sense that it runs in IRQ context itself: it must not call services.

## Originally FRANK Dev API (slot 124, dos_frank.h)

The typed `dos_frank_api` lists implemented `fk_*` services for time, input,
text, graphics (including warp/affine/span), push PCM, RTC and main-thread
compatibility. No optional stub is returned as an implemented function.
The `fk_sym` accessor also exposes implemented FRANK named exports with
original FRANK types (including its libc alternatives); it does not expose
foreign process termination functions (`exit`, `abort`, `__fk_assert_fail`,
`fk_thread_exit`). In native programs use the native CRT's `exit`, not the
Frank ELF startup/unwind ABI. Thread calls are main-thread-only, not a new
scheduler. The Frank libc FILE, stat, time_t and errno ABIs are not native
DOS libc types. Do not mix these objects across the two libraries.

## Originally PicoMite API (slot 125, dos_picomite.h)

The shared `pmapp_services` declaration retains the original APP layout.
Native code can call console, time/RTC, input, file/directory services (flags
`DOS_PICOMITE_O_*`), MODE
1..5, palette, mouse, callback PCM and the original double table (`DOS_PICOMITE_DOUBLE_*` slots). Use the
existing native malloc/free/exit for lifetime management: APP-specific
`alloc`, `release`, `leave` are NULL here. Unimplemented hardware and
network slots are NULL, not success stubs. Native access does not allocate
an APP image, switch to PSP, or reserve the APP's private heap.

File results and directory conventions retain the PicoMite/FRANK adapters'
semantics; they are not DOS INT 21h results. Graphics share one lease with
FRANK; use one layout at a time, and do not reuse framebuffer pointers
across mode changes. FRANK push audio and PicoMite callback audio share one
SB16 lease; stop one before using the other. Video and audio are restored
on native process return/exit, just as for the existing external ABIs.
