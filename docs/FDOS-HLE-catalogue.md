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

## Shared Huffman decode loop (ID 11)

Base: `c88da0ae6c217bb7b43377568405a2c1f603c8fe`. The 45-byte loop is identical and unique in the unpacked WOLF3D.EXE (16178h) and WOLF8086.EXE (177E6h). The addresses are evidence only. No game name, load address, masked operands or game-specific renderer is used. The separate 70-byte segmented loop is not admitted yet.

The replacement executes complete output iterations, not the enclosing function. AX is the exclusive destination end, DI the destination cursor, CH/CL the current source byte/one-hot bit, SI the next input byte, BX the current live SS-relative node, and SS:[BP-12] the root. It restores the exact final DX/BX/CX/SI/DI, CMP flags, IP and instruction charge, including the eager input reload on the last bit. It may return to the same loop entry after a bounded prefix. Setup, VGA/MMIO, segment changes and function epilogue remain on the ordinary path.

A 16-entry lazy four-bit table is local to the invocation, not retained across guest writes. The input and output ranges are bounded, direct conventional memory only, no wrapping or output aliases with input/tree/root/code. No guest mutation occurs before a complete output iteration has been staged and the IRQ/deadline/budget checks pass. Writes use normal code invalidation. The existing slice budget is preserved. No persistent SRAM table; +16 bytes of statistics with XLAT_LOG. `HLE5 huff/huff_us/insns/bytes` counts successful chunks (not whole function calls), native implementation time, charged instructions and output bytes. Reuse in independent applications and speedup vs ordinary JIT require further executable and hardware evidence; two builds of one game are not proof of independent adoption. Next: measure, then investigate RLEW/Carmack and the segmented Huffman variant without adding application-specific functions.

## Microsoft C near/far string routines (IDs 12–15)

Base: `d06dae30404980a27f7b6bc233d7592793ce1d3e`. Complete signatures and runtime evidence: FDOS-JIT-architecture.md §69. ID 12: near strcpy (50 bytes); ID 13: far strcpy (54 bytes); ID 14: far strcmp (41 bytes); ID 15: far strlen (23 bytes). No relocation or masked operands. The source and destination may occupy different real-mode segments. Only bounded, non-wrapping direct RAM is admitted; the original code handles refused cases. For strcpy, overlapping ranges and aliases with the active frame or signature are refused before mutation. The shared implementation preserves register high halves, the actual BP/DS stack stores, FLAGS, return CS:IP and all other visible state. HLE6 counts successful calls and implementation microseconds per ID. These are general CRT replacements, not benchmark-specific HLE. Independent application matches and hardware speedup remain to be established.
