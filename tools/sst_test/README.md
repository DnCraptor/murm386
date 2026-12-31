# The CPU against a real 386

Two sets of tests that were made on real processors, for XRIP (`src/xrip386/cpu.c`) and for the fast interpreters with XRIP behind them (`run_guest()`), built for ARM and run under `qemu-arm` as `tools/fast16_test` is. The other tests of the CPU compare the fast interpreters and the traces with XRIP; these compare XRIP itself with the hardware.

The runner follows `tests/sst_test.c` and `tests/test386_test.c` of Pico-386 (xrip, MIT).

## Single instructions

[SingleStepTests/80386](https://github.com/SingleStepTests/80386), `v1_ex_real_mode`: 941 files, one for an opcode, with 500 to 2500 tests each: one instruction in real mode, the registers and the memory before and after it on a 386EX. The data is not in this repository (580 MB, 1.6 GB unpacked).

```sh
tools/sst_test/run.sh /path/to/80386/v1_ex_real_mode          # all, two minutes
tools/sst_test/run.sh -v /path/to/80386/v1_ex_real_mode D2    # the files D2*, with the first failures
```

It prints the files with failures and a total for XRIP, then the total for the fast interpreters. Flags that Intel leaves undefined are not compared (`80386.csv`), nor are the tests of `revocation_list.txt`.

Result on v1.53 with the shifts and `IDIV` below put right, the same for XRIP and for the fast interpreters:

| | Tests |
|---|---:|
| passed | 1 618 121 |
| failed where the 386 raises an exception | 140 560 |
| failed otherwise | 18 |

Run one instruction at a time, the fast interpreters leave most of them to XRIP: this run tests XRIP twice rather than them.

What differs:

- **Exceptions that XRIP does not raise** are nearly all of it. In real mode a 386 raises #GP or #SS when an operand goes past offset FFFFh of its segment, and #UD for `LOCK` before an instruction that cannot have it. XRIP wraps and ignores the prefix, as an 8086 does. Programs do not count on these.
- **`IN EAX`** (5 tests) reads 7FFFFFFFh from a port without a device on the 386EX, FFFFFFFFh here: the test bench, not the CPU.
- Thirteen single tests of far pointers and string instructions with 67h.

Found with these tests and put right, in XRIP, in the fast interpreters and in the traces:

- **`SHL` and `SHR` of a byte by 16 or 24** (`D2.4`, `D2.5`, 278 tests): a 386 leaves bit 0 of the byte in CF after `SHL`, bit 7 after `SHR`, as at a count of 8, and OF after `SHL` follows it. CF was 0.
- **`IDIV` by a byte** (`F6.7`, 9 tests): a 386 raises no exception when the size of the dividend without its bit 14 gives a quotient of -128; AL is 80h then. XRIP raised #DE.

## test386.asm

[barotto/test386.asm](https://github.com/barotto/test386.asm) is a ROM that tests real and protected mode, paging, faults and most instructions, and writes the number of its test to port 190h. Build it with `make` there (it needs `nasm`), `CPU_FAMILY equ 3` in `src/configuration.asm`.

```sh
tools/sst_test/run.sh --rom /path/to/test386.bin
```

Result on v1.53: tests 00h to 11h pass, XRIP and the fast interpreters stop in test 12h, "Other memory access faults", at F000:A33C: a write that must fault does not.
