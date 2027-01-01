# Java (miniJVM) on frank-dev: how the port was made to run

## The pieces
- `build.sh`: `build-lang/java.elf` and `build-lang/minijvm_rt.jar` (javac 8,
  or newer with `--release 8`), with the package `fk` made from `<fk.h>`
  (`lang/common/fkapi.py java`) and the licences in the jar's META-INF.
- `java_frank.c`: `main` (the class, a `.java`'s class, or a jar), the poll
  from the interpreter's backward branches (`fk_yield` every 5 ms), and the
  uncaught exception sent to the IDE (`fk_error_at`).
- `fk_java.c`: the natives of the package `fk`.
- `jvm_heap.c`: the JVM's memory, an mspace of dlmalloc in one block.
- `posix_frank.c`, `net_frank.c`, `compat/`: what miniJVM wants of POSIX,
  over the board's threads, files and sockets.

## What it took (the changes in third_party/minijvm say "Altered for frank-dev")
- Spin locks spun forever. `__sync_bool_compare_and_swap` is LDREX/STREX, and
  a STREX to PSRAM never succeeds. `utils/spinlock.h` now uses plain reads and
  writes; the threads are cooperative, so that is atomic.
- Memory. Hello needs about 4.6 MB of the JVM's own blocks, tens of thousands
  of them. From the run's heap each block costs 32 bytes more, so 8 MB was not
  enough. `jvm_heap.c` gives them an mspace in one block (8 bytes each). More
  savings:
  - the constant pool's strings are made at their size, not doubled up from
    32 bytes a byte at a time;
  - a new string starts at 16 bytes;
  - without the JIT, the JIT's two label lists per method go at once;
  - `-Xmx4M`.
- What looked like corrupted memory was memory running out. miniJVM does not
  check most of its allocations: a NULL string's `data` read from address 0
  (the boot ROM: 0xf0000000...), and a class's parse ran on with lengths read
  from ROM. `jvm_heap.c` now ends the run with "java: out of memory" when the
  mspace is full.
- Start-up went from 7.1 s to 4.0 s. The jar now stays open (it was opened
  and its directory read for every class). A classpath entry's `isDir` is
  asked once: a `stat` on the card takes 10 ms, and it was asked for every
  class (3 s).

## Tracing
`/frankdev/tmp/java.trace` makes a run say more:
- `1` traces. The JVM's messages are copied to `/frankdev/tmp/java.log`; the
  threads' waits, the heap's peak, the jar's reads and the `stat`s go to the
  console; `heap.log` gets main's address (for addr2line).
- `3` does the same with the run's own malloc instead of the mspace.

Delete the file for normal runs. `utils/d_type.h` takes `FRANK_HOSTTEST`
for a build on the Mac with the host's malloc. The host build also needs
stubs for `mbedtls_net_*`, `sslc_*` and `frank_jvm_*`, and `jit.h`'s
`JIT_ENABLE` set to 0; it is the quickest way to measure what a program
needs.

## Numbers (PGA, 504 MHz)
- Start: about 4 s, 290 classes for Hello.
- The sieve: 208 ms.
- Memory: Hello peaks at 4.6 MB, a program with lambdas, a thread and
  `String.format` at 5.5 MB, of the 6.2 MB the JVM gets.
