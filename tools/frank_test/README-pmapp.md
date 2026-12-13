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
