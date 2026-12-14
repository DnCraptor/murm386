# Original PicoMite SDK applications — hardware UAT

Use the unmodified examples from frank-dev commit
`ab53dbd596049701e0a99f84ee65feaacbfca550`, under
`third_party/picomite/tools/sdk/`. The SDK README specifies Arm GNU
Toolchain 13.3 and Python 3. Build from that SDK directory:

```
python build.py out/hello.app examples/hello.c
python build.py out/filetest.app examples/filetest.c
python build.py out/sramtest.app examples/sramtest.c --psram
python build.py out/sndtest.app examples/sndtest.c
```

Copy the resulting APP files without padding to the DOS volume. Do not
change the original sources or convert the binaries to ELF/EZ.

| DOS command | Expected / purpose |
| --- | --- |
| `HELLO.APP code` | Exit 3 |
| `HELLO.APP leave` | Nested leave, exit 42 |
| `HELLO.APP alloc` | Exit 0, service allocations cleaned up |
| `HELLO.APP` | Arguments, heap, clock, optional 4 MiB allocation/readback; allocation depends on available PSRAM |
| `HELLO.APP loop` | Ctrl+C via poll; exit 1 if handled by the application |
| `HELLO.APP take` | Ctrl+C via break_take; exit 0 if handled by the application |
| `FILETEST.APP C:` | 0 failed; 1 MiB file transfer in both directions, directory and file operations |
| `SRAMTEST.APP` | `sramtest: all as expected`, exit 0; v2 SRAM code/data and cross-segment calls |
| `SNDTEST.APP load` | Audio while computing for five seconds; approximately 43.1 fills/s |
| `SNDTEST.APP files C:` | 1 MiB write/read under audio load; readback PASS |
| `SNDTEST.APP twice` | Second simultaneous audio_start returns -2, then restart works |
| `SNDTEST.APP end` | Sound stops on return |

Use a test card with no valuable `C:/ft_dir` or `C:/sndtest.bin`:
filetest removes its own test paths before running, and sndtest writes
and removes its test file. Run the audio tests using the configured
output; listen for gaps and post-exit silence. Record the longest fill
interval reported by sndtest; do not infer audible quality from an exit
code alone. The synthetic PMAUDIO test already passes on target (P1.24).

The original `iotest.c` targets PC3-specific free GPIOs, buses and RTC.
Do not run it as an acceptance test on Murmulator without a board-aware
I/O implementation. GPIO/ADC/PWM/bus/COM/network services are not yet
implemented for APP. MMBasic USER modules are not standalone APPs.
