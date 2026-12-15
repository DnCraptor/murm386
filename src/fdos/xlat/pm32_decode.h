/* Independent PM32 front end. No real-mode cache or runtime ABI changes. */
#ifndef FDOS_PM32_DECODE_H
#define FDOS_PM32_DECODE_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Register numbering is the x86 encoding, not the ARM allocation. For
 * width=8, 4..7 are AH..BH; for width=16/32 they are SP..DI. */
enum { PM32_NONE, PM32_REG, PM32_MEM, PM32_IMM };
enum { PM32_ES, PM32_CS, PM32_SS, PM32_DS, PM32_FS, PM32_GS };
enum { PM32_NO_REG = 0xff, PM32_NO_EDGE = 0xffff };
enum {
    PM32_MOV, PM32_LEA, PM32_MOVZX, PM32_MOVSX, PM32_XCHG,
    PM32_ALU, PM32_INCDEC, PM32_NOT, PM32_NEG, PM32_SHIFT,
    PM32_SHLD, PM32_SHRD, PM32_MULDIV, PM32_IMUL,
    PM32_PUSH, PM32_POP, PM32_CALL, PM32_JMP, PM32_JCC,
    PM32_CALL_IND, PM32_JMP_IND, PM32_RET, PM32_LOOP,
    PM32_SETCC, PM32_STRING, PM32_NOP, PM32_LEAVE,
    PM32_CBW, PM32_CWD, PM32_CLD, PM32_STD,
    PM32_STACK, PM32_FLAGS, /* sub: original opcode */
    PM32_BIT, PM32_SCAN, PM32_XLAT, PM32_BOUND, PM32_ADJUST,
    PM32_SEG_READ, PM32_SEG_PUSH, PM32_ARPL, PM32_FPU, PM32_IO, PM32_IF,
    PM32_SEG_LOAD, PM32_SEG_POP, PM32_SEG_PTR, PM32_SYS_QUERY,
    PM32_SYS_READ, PM32_SYS_LOAD, PM32_SYS_TABLE, PM32_SYS_CLTS,
    PM32_SALC, PM32_FAR, PM32_TRAP
};
/* System callback selector: segment loads use the x86 segment number. */
enum { PM32_SYS_LAR=6, PM32_SYS_LSL, PM32_SYS_VERR, PM32_SYS_VERW,
       PM32_SYS_SLDT, PM32_SYS_STR, PM32_SYS_SMSW, PM32_SYS_LLDT, PM32_SYS_LTR,
       PM32_SYS_SGDT, PM32_SYS_SIDT, PM32_SYS_LGDT, PM32_SYS_LIDT, PM32_SYS_CLEAR_TS,
       PM32_SYS_LMSW, PM32_SYS_CR_READ, PM32_SYS_CR_WRITE,
       PM32_SYS_DR_READ, PM32_SYS_DR_WRITE,
       PM32_SYS_FAR_CALL, PM32_SYS_FAR_JMP, PM32_SYS_FAR_RET,
       PM32_SYS_INT, PM32_SYS_INTO, PM32_SYS_IRET, PM32_SYS_HLT };
/* FPU sub: ESC opcode - D8 | ModR/M group << 3, or standalone WAIT.
 * Operand size is still in width; a.reg is ST(i), not a GPR.
 * The memory extent is independent of operand size except environment forms. */
enum { PM32_FPU_WAIT = 64 };
unsigned pm32_fpu_mem_bytes(unsigned sub,unsigned width,bool *write);
/* ALU sub matches group 1 /reg, plus TEST=8. SHIFT and MULDIV sub
 * match the original /reg. LOOP sub is opcode E0..E3 minus E0.
 * STRING sub is its original opcode A4..AF. JCC/SETCC sub is the x86 cc.
 * Each operand carries its own size; IMUL has up to three operands.
 * CALL/RET/PUSH/POP width is operand size, independent of address size. */
typedef struct {
    uint32_t disp; /* modulo 2^32; 16-bit address wraps before adding segment */
    uint8_t base, index, scale, seg; /* scale exponent 0..3 */
} pm32_ea_t;
typedef struct {
    uint32_t imm;
    uint8_t kind, reg, width;
} pm32_operand_t;
typedef struct {
    uint32_t ip, target;
    pm32_ea_t ea;
    pm32_operand_t a, b, c;
    uint8_t op, sub, len, width, addr_width, rep, segment;
    /* segment: explicit override or PM32_NO_REG. ea.seg: effective segment. */
} pm32_insn_t;

/* Decode only an explicitly admitted instruction. The caller supplies bytes
 * from one validated direct code window. Never read beyond available or 15.
 * False means stop BEFORE this instruction, not skip an unknown length. */
bool pm32_decode(const uint8_t *bytes, size_t available, uint32_t eip, pm32_insn_t *out);

#define PM32_REGION_INSNS 96u
typedef struct {
    pm32_insn_t insn;
    uint16_t fall, taken; /* indices in nodes, or PM32_NO_EDGE (external) */
} pm32_node_t;
typedef struct {
    uint16_t count;
    pm32_node_t nodes[PM32_REGION_INSNS];
    /* Discovery only: nodes[i].insn.ip and .len, packed. One overlap scan
     * reads 480 bytes instead of every 52-byte node. */
    uint32_t start[PM32_REGION_INSNS];
    uint8_t len[PM32_REGION_INSNS];
} pm32_graph_t;
/* Reachable instruction graph from entry within a single direct code window.
 * Follow near direct branches/fall-through, never cross a CALL/RET boundary.
 * Unsupported, out-of-window, overlapping and capacity-limited edges exit to
 * their full guest EIP. The caller owns the workspace; no dynamic allocation. */
bool pm32_discover(const uint8_t *bytes, size_t available, uint32_t base,
                   uint32_t entry, pm32_graph_t *graph);
/* As pm32_discover, but an instruction other than the entry for which stop
 * returns true is not discovered: its edges exit to its guest EIP. The
 * cache uses this to end a region at code already published elsewhere,
 * instead of translating the same instructions once per root. */
typedef bool (*pm32_discover_stop_fn)(void *context, uint32_t ip);
bool pm32_discover_until(const uint8_t *bytes, size_t available, uint32_t base,
                         uint32_t entry, pm32_graph_t *graph,
                         pm32_discover_stop_fn stop, void *context);
/* As pm32_discover_until, but bytes is filled on demand: before decoding at
 * offset off, fill(fill_context, off, n) must make bytes[off, off+n) valid
 * (n <= 15). The cache copies only the guest chunks the graph reads.
 * This cache path may also include one nearby straight-line CALL rel32
 * ending in RET. CALL.taken enters the leaf, CALL.fall and RET.taken
 * identify the predicted continuation. RET must check the actual EIP. */
typedef void (*pm32_discover_fill_fn)(void *context, uint32_t off, uint32_t n);
bool pm32_discover_fill(const uint8_t *bytes, size_t available, uint32_t base,
                        uint32_t entry, pm32_graph_t *graph,
                        pm32_discover_stop_fn stop, void *context,
                        pm32_discover_fill_fn fill, void *fill_context);
#endif
