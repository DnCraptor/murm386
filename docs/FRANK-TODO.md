# FRANK Dev integration — TODO

## Deferred UAT

- GCC `cc1.elf`: confirm compiling a small preprocessed C file (`-O2 TEST.I -o TEST.S`), inspect generated assembly, test return code and repeated execution, then exercise the full toolchain. Loader and compiler startup were confirmed; compilation is not yet verified.
- Ctrl+C: implement cooperative cancellation of native FRANK applications, including GCC waiting on console input. Preserve FDOS INT 23h semantics for ordinary DOS programs and unwind native runtime contexts safely. Upstream GCC signal handlers are stubs.

## Next

- Extend elf2ez (host and DOS) to emit flat EZ named imports, shared import veneers and a synthetic entry calling `__ez_frank_start_v1`. Preserve optional init/fini and constructor arrays. Audit and convert the original FRANK Dev applications.
- Extend named imports to XIP separately (not supported by the flat relocation).
- PicoMite APP v1/v2 loader.
