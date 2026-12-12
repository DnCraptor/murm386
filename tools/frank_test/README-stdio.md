# Frank stdio stage 2a

Build the test with Frank's normal compiler from the frank-dev checkout:

```
python tools/fkcc -O2 -o FKFILE.ELF /path/to/murm386/tools/frank_test/file_smoke.c
```

Copy FKFILE.ELF (or rename it to FKFILE.COM) to a writable DOS directory.
Run `FKFILE.COM` (or `FKFILE.ELF` explicitly); expect `Frank file I/O OK
(8205 bytes + append)` and exit code 42. It creates, renames and removes
FKIO.TMP and FKIO2.TMP. Use a separate test directory without these names.
Run with argument `x` to test exit(43) with FKEXIT.TMP still open;
its contents must be `exit`, and it must be possible to delete the file.
Run with output redirection to verify the standard streams.

Host-only stream-layer test with a mock FDOS backend (not a firmware build):

```
mkdir -p /tmp/frank-test-include
: > /tmp/frank-test-include/pico.h
cc -std=c11 -Wall -Wextra -Werror -DPICO_RP2350=1 \
   -I/tmp/frank-test-include tools/frank_test/stdio_host_test.c -o /tmp/frank-stdio-test
mkdir -p /tmp/frank-stdio-work
(cd /tmp/frank-stdio-work && /tmp/frank-stdio-test)
```

The FILE ABI is opaque. File data is binary-transparent even in `r`/`w`
mode, matching Frank's FatFS stream semantics. Standard DOS output streams
translate LF to CRLF; DOS input uses its cooked console/redirected input.
Relative filenames are interpreted from the executable directory supplied
in argv[0]; drive-qualified DOS paths remain explicit. DOS filename and
filesystem restrictions apply. Open/delete use the FDOS LFN backend;
rename uses the existing DOS short-name service. The path limit is 255
bytes including the directory prefix (excluding NUL). stat, directories,
POSIX descriptors, and Unicode conversion are outside this stage.
