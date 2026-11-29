# HLE catalogue: Microsoft C long arithmetic

Base: `4c0164e4b349b3910b5ffe7ebccb514759ac986c` (jit). The HLE catalogue is in `src/fdos/xlat/xlat_hle.c`; IDs 1–4 are shifts, 5 is retired, 6–7 are strings, 8–10 are signed long division/remainder.

| ID | ABI | Complete signature | Evidence |
|---:|---|---:|---|
| 8 | near, RET 8 | 156 bytes | CheckIt 1.10a, MZ image offset E5A8h |
| 9 | far, RETF 8 | 156 bytes | CheckIt 3.03C, EXE file offset 339F2h |
| 10 | far, RETF 8 | 162 bytes | CheckIt 3.03C, EXE file offset 33A8Eh |

These are complete byte signatures; offsets identify the samples only, never the recognition condition. The latter two are outside the main MZ image. Dynamic invocation of these three signatures has not been confirmed in the available traces. Do not interpret catalogue growth as measured speedup. Do not add short leaf functions merely because they can be recognized.

The source functions normalize signed arguments in place, then use a small-divisor two-DIV path or a wide-divisor loop shifting both 32-bit operands one bit at a time. HLE computes the normalization count with CLZ, performs one unsigned 32-bit division and computes the original quotient correction and CX side effect. Signed magnitudes use unsigned arithmetic, including INT32_MIN. Return DX:AX, CX, flags, stack writes and callee cleanup follow the actual machine code. Zero divisor, non-direct/overlapping stack, pending IRQ, TF, insufficient budget or expired deadline refuse before any write. The original code handles exceptions. As with existing HLE, IRQ boundaries are atomic at the function level.

`HLE4` reports per-signature successful calls and implementation time (microseconds, same scope as HLE3). Three more entries in each PSRAM statistics array add 24 bytes with XLAT_LOG; no extra SRAM table or new instruction in ordinary link dispatch. Signature length limit becomes 162 bytes; the existing binding length is uint8_t. Catalogue uses Flash. The reference ARM test `--hle` includes original near/far DIV/MOD bodies, compares all GPR/flags, segment bases, stack bytes and charged instructions, and checks refusal/mutation. Full firmware and ARM test still require execution on target or qemu-arm.

Next: identify expensive repeatedly executed library/engine routines from *actual* executable images and logs (Wolf3D decompression/rendering candidates, CRT math); verify the whole ABI and exact body before addition. Static selection at development time, not a runtime cost heuristic. Persistent code across process changes remains last priority.
