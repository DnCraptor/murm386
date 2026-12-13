# PicoMite APP image loader, phase 1

Reference: frank-dev `ab53dbd5`, `third_party/picomite/loader/pmimg.h`,
`third_party/picomite/tools/sdk/mkimage.py` and `src/app/app.c`.

`src/compat/frank/pmapp_image.h` contains the format/relocation core only.
It decodes the 64-byte v1 header and optional 20-byte v2 extension, computes
minimum memory requirements, loads the image through a bounded read callback,
checks CRC-32, applies ABS32/MOVT, copies the SRAM part and clears both BSS areas.
No services are called and no loaded code is executed by this phase.

The caller must allocate aligned image and SRAM destinations, supply their
actual ARM addresses and own all cleanup. The heap starts at the first
8-byte-aligned byte after the image and BSS. The minimum area does not include
alignment slack for the original allocation. The stack plan uses the upstream
32 KiB default and 16 KiB firmware margin. It is not an allocation policy.
On error the destination contents are invalid and must be discarded.

The decoder intentionally accepts applications only, not USER modules. It
rejects unknown flags, unsupported service versions, inconsistent lengths,
overlapping relocation records and MOVT together with v2 (rejected by the
upstream SDK). Relocation-free files cannot be distinguished from `--fixed`
files by their headers: accept those only at their linked base for now.

## Host test

From the repository root with a C compiler:

    cc -std=c11 -Wall -Wextra -Werror tools/frank_test/pmapp_image_test.c -o pmapp_test
    ./pmapp_test

Optionally pass actual APP files produced with the upstream SDK, for example:

    ./pmapp_test hello.app sramtest.app

The optional check uses synthetic target addresses and never executes Thumb
code. It does not establish that a given board has enough free memory.

Next: implement the process-owned allocations and PicoMite service-table
adapter; preserve PSP/PSPLIM and unwind the APP exit path before integrating
with FDOS EXEC and Commander. No firmware rebuild is needed for phase 1.

## Phase 2: service ABI and process-stack runtime

`pmapp_abi.h` mirrors the complete PicoMite v1 service table (348 bytes on
ARM), start descriptor and 43-entry double-function table at the pinned
upstream revision. `pmapp_runtime.c` connects the image loader to a platform
backend (`pmapp_host`), allocates aligned image/SRAM/stack storage, tracks
additional service allocations and releases them on return or `leave()`.
The PSRAM allocation size is a caller policy, not a fixed reservation.
Missing mandatory console/time/poll callbacks or a double symbol reject
execution before allocating or entering the image. Optional services return
errors or report absent hardware; unsupported void operations are no-ops.

`pmapp_stack.S` is RP2350-only. It requires privileged MSP thread mode and
retains an MSP recovery frame while the image runs on PSP with PSPLIM. The
normal return and `leave()` path restore PSP, PSPLIM, CONTROL, PRIMASK and
callee-saved registers (including FP when enabled). Only one APP can be
active; services and leave must run in thread mode on the same core. The
backend must not call the existing FDOS MSP-only nonlocal exit path from PSP.
The MSP must have enough space for exceptions and the platform must audit
interrupt/BIOS bridge assumptions before wiring the entry into FDOS.

`pmapp_fdos_run` now binds the runtime to an existing native FDOS child.
It uses the child-owned physical PSRAM heap (no DOS MCB fallback), tracks
SRAM allocations separately, reserves 512 KiB of PSRAM plus alignment/stack
slack, and uses an FDOS bounce buffer. It supplies the complete 43-entry
double table, console/cooked keys, virtual RTC, time and cooperative break.
File operations use DOS handles and translate DOS errors to FatFs result
numbers. Files and directories have separate 8/4-slot tables. Seek past EOF
extends a writable file, clamps a read-only file; zero-byte writes are no-ops
except for the explicit truncate/extend service. The actual length is checked
after extension/truncation. Open handles are closed after leave/return, or by
FDOS's child cleanup after a DOS terminate request.

Drive letters are DOS letters, not FRANK's SD aliases. CWD starts at the
DOS current directory and changes are APP-local; parent CWD stays unchanged.
Directory iteration returns lower-case canonical DOS 8.3 names, without dot
entries (the PicoMite SDK synthesizes those). Existing FDOS LFN limitations
apply to rename and directory creation. `con_screen(0)` suppresses console
output here; there is no separate APP serial-console stream. Raw/held keys,
video, gamepads, mouse, audio and hardware/network services are not bound yet.

The three runtime sources are enabled only for rp2350-arm-s. DOS EXEC now
recognizes the eight-byte PICOIMG magic; use HELLO.APP directly (no conversion
or executable renaming). Only load-and-go on RP2350 ARM with QSPI PSRAM is
supported. The existing native child path creates the PSP, DOS stack, argv
and heap owner; its 32 KiB MSP hosts the loader and interrupt handlers while
the APP runs on its own PSP. The backend validates the image in the child;
a loader failure prints an ARM APP diagnostic and exits with code 255.
Commander recognizes .APP in its executable list and RUN command.
Firmware/ARM execution, including PSP-to-BIOS bridging and exceptional
termination, remains unverified. SRAM allocations may return NULL on direct
PSRAM builds as on paging builds, permitting the APP stack's PSRAM fallback.

Host regression (from repository root):

    cc -std=c11 -Wall -Wextra -Werror -fsanitize=address,undefined -g -no-pie \
       tools/frank_test/pmapp_runtime_test.c src/compat/frank/pmapp_runtime.c -o /tmp/pmapp-runtime
    /tmp/pmapp-runtime

Expected: `APP runtime: OK`. This uses a mocked ARM entry and leave, not
execution on ARM. The real PSP trampoline can be assembled with Clang:

    clang --target=arm-none-eabi -mcpu=cortex-m33 -mthumb -mfloat-abi=soft \
        -c src/compat/frank/pmapp_stack.S -o /tmp/pmapp-stack.o
    clang --target=arm-none-eabi -mcpu=cortex-m33 -mthumb -mfpu=fpv5-sp-d16 \
        -mfloat-abi=softfp -c src/compat/frank/pmapp_stack.S -o /tmp/pmapp-stack-fp.o

Hardware tests after FDOS wiring: original SDK hello.app (quiet/code/leave/
alloc/keys/loop/take) and sramtest.app. Pay particular attention to repeated
execution, Ctrl+C, nested calls, the APP's own stack switches and cleanup.

Host regression of the FDOS binding (simulated DOS backend, real pmapp_run):

    cc -DPMAPP_FDOS_HOST_TEST -std=c11 -Wall -Wextra -Werror \
       -fsanitize=address,undefined -g -no-pie \
       tools/frank_test/pmapp_fdos_test.c src/compat/frank/pmapp_fdos.c \
       src/compat/frank/pmapp_runtime.c -lm -o /tmp/pmapp-fdos
    /tmp/pmapp-fdos

Expected: `APP FDOS services: OK`. Covers APP-local cwd, I/O chunking,
open/append/truncate/extend (including silent disk-full failure), directory
iteration, return/leave cleanup, corrupt CRC, missing double routine, repeat
execution and host-side double adapters. This is not a real SD/FAT test.
