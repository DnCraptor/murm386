/* PM32 native ABI. Independent link namespace, shared XRIP flag ABI. */
#ifndef FDOS_PM32_NATIVE_H
#define FDOS_PM32_NATIVE_H
#include "pm32_decode.h"
#include "xlat.h"

#if XLAT_PM32_POLL_AB
/* Core 0 only. Select after a JITMEM reset, before compiling a new group. */
enum { PM32_AB_DEFAULT, PM32_AB_OLD_POLL, PM32_AB_OLD_SP, PM32_AB_RETURN, PM32_AB_RETURN_IRQ };
extern uint8_t pm32_ab_mode;
#endif
#define PM32_LINK_SLOTS 256u
#define PM32_PAGE_SHIFT 12u
#define PM32_BLOCK_INSNS 16u
#define PM32_EXT_BASE 0x100000u

typedef struct {
    uint32_t eip, code; /* code=0: absent; otherwise a live Thumb entry */
} pm32_link_t;
static inline unsigned pm32_link_slot(uint32_t ip)
{
    return (ip ^ (ip >> 8) ^ (ip >> 16)) & (PM32_LINK_SLOTS - 1u);
}

/* Only the flat, direct, unpaged context may enter. The owner guarantees
 * that all source pages (both RM16 and PM32) are protected in write_pages,
 * all links remain live for the duration of the call, and no asynchronous
 * writer can modify them. Nonzero page byte means native store must exit
 * BEFORE the instruction; the caller invalidates code before reentry.
 * mem+linear is valid in [0, x.mem_size) and [1 MiB, ext_end), nowhere else.
 * low_lim, ext_span and ext_lim are derived from x.mem_size and ext_end (the
 * native guards read them): set them all with pm32_runtime_set_memory(), or
 * PM32_MEM_INIT() next to the same x.mem_size.
 * x.lazy_op must be resolved or a completed XRIP lazy operation, not pending.
 * x.lazy_cf must mirror EFLAGS.CF when lazy_op=0. x.wall_deadline is required.
 * Helpers are ordinary AAPCS calls; they cannot run guest code or change mode.
 * The caller owns the tables, code buffers, source validation and cache.
 */
typedef struct {
    xlat_rt_t x; /* must be first, for existing flag helper ABI */
    uint32_t ext_end;
    uint32_t ext_span;          /* ext_end - 1 MiB */
    uint32_t ext_lim[3];        /* 1/2/4-byte access: offset from 1 MiB < lim */
    uint32_t low_lim[3];        /* 1/2/4-byte access: linear < lim */
    const uint8_t *write_pages;
    uint32_t page_count;
    const pm32_link_t *links;
    uint32_t dispatch, leave;
    uint32_t (*condition)(xlat_rt_t *, uint32_t);
    uint32_t (*resolve)(xlat_rt_t *);
    /* Optional: validate a cached target and publish its link. Must NOT
     * compile, execute guest code, evict live code, or modify guest state. */
    uint32_t (*link_miss)(void *runtime, uint32_t eip);
    /* Refreshed on each XRIP -> PM32 entry; never embedded in cached code.
     * CS stays zero; ES/SS/DS use x.seg_base, FS/GS use this pair. */
    uint32_t fs_gs_base[2];
    uint16_t segment_selectors[6];
    /* Execute one prevalidated x87 form. False: no guest change, XRIP
     * must execute at the original EIP. AX status output uses x.gpr[0]. */
    uint32_t (*fpu)(xlat_rt_t *,uint32_t ctl,uint32_t linear);
    /* IO callback: 0 refuses before effects; 1 completed; 2 completed,
     * leave at next EIP (IRQ/shadow). IN returns all 32 bits in io_value.
     * PM32_IO_VGA_SRC: value is a VGA address, not data; the callback
     * must preflight the OUT before reading the source latch. */
    uint32_t (*io)(void *runtime,uint32_t ctl,uint32_t value);
    uint32_t io_value;
    /* Physical VGA aperture callbacks; never an ordinary RAM pointer.
     * Both are optional (host tests and other backends may omit them). */
    uint32_t (*vga_read)(uint32_t address,unsigned bytes);
    void (*vga_write)(uint32_t address,uint32_t value,unsigned bytes);
    /* Optional bulk REP MOVSD into the VGA aperture, as XRIP's
     * rep_movsd_to_video: copy whole dwords of len bytes from guest RAM
     * at src to VGA at dst in one plain chain-4 write span, or nothing.
     * Returns the bytes copied (a multiple of 4, possibly fewer). */
    uint32_t (*vga_copy)(uint32_t src,uint32_t dst,uint32_t len);
    /* Descriptor/system operations: 0 refuse without effects, 1 continue,
     * 2 complete and leave at next EIP. Results use existing io_value.
     * Transfer refusals are completed by XRIP after the native frame leaves. */
    uint32_t (*system)(void *runtime,uint32_t ctl,uint32_t value);
    uint32_t transfer_ctl; /* original ctl plus instruction length; io_value is operand */
#if XLAT_LOG
    uint32_t side_kind, side_addr;
#endif
} pm32_runtime_t;
/* Accesses of b bytes at offset o fit in [0, end) iff o < PM32_LIM(end, b). */
#define PM32_LIM(end,b) ((end)>=(b)?(end)-(b)+1u:0u)
#define PM32_LIMS(end) {PM32_LIM(end,1u),PM32_LIM(end,2u),PM32_LIM(end,4u)}
#define PM32_MEM_INIT(low,end) .ext_end=(end),.ext_span=(end)-PM32_EXT_BASE, \
    .ext_lim=PM32_LIMS((end)-PM32_EXT_BASE),.low_lim=PM32_LIMS(low)
static inline void pm32_runtime_set_memory(pm32_runtime_t *rt,uint32_t low,uint32_t end)
{
    const uint32_t span=end-PM32_EXT_BASE;
    rt->x.mem_size=low; rt->ext_end=end; rt->ext_span=span;
    for(unsigned i=0;i<3u;i++) {
        rt->ext_lim[i]=PM32_LIM(span,1u<<i); rt->low_lim[i]=PM32_LIM(low,1u<<i);
    }
}
#define PM32_IO_OUT 0x100000u
#define PM32_IO_CLI 0x200000u
#define PM32_IO_STI 0x400000u
#define PM32_IO_VGA_SRC 0x800000u
/* ctl: port | bytes<<16 | OUT [| VGA_SRC], or CLI/STI. */
#define PM32_SYS_OP16 0x100u
#define PM32_SYS_SHADOW 0x200u
#define PM32_SYS_INDIRECT 0x400u
#define PM32_SYS_REG_SHIFT 12u
#define PM32_TRANSFER_LEN_SHIFT 12u /* only in transfer_ctl, never callback ctl */
/* system ctl low byte: segment number or PM32_SYS_* operation.
 * Far immediate selector occupies bits 31:16; special register 14:12. */
enum { PM32_SIDE_OTHER, PM32_SIDE_MEMORY, PM32_SIDE_CODE };
/* PM32-only exits: the instruction is charged once. DE/BR and TRANSFER
 * leave EIP at the instruction start; CR0 leaves it at the successor. */
enum { PM32_EXIT_DE=0x100, PM32_EXIT_BR=0x105, PM32_EXIT_CR0=0x200,
       PM32_EXIT_TRANSFER=0x201 };
/* ctl: op | group<<3 | ST(i)<<6, or MEM/WAIT; OP16 selects 14/94-byte
 * environment/state format. The memory extent is guarded by the emitter. */
#define PM32_FPU_CTL_MEM   0x200u
#define PM32_FPU_CTL_WAIT  0x400u
#define PM32_FPU_CTL_OP16  0x800u

typedef struct { uint32_t entry, dispatch, leave, size; } pm32_trampoline_t;
typedef struct {
    uint32_t eip, offset;
} pm32_native_entry_t;
typedef struct {
    uint32_t size;
    unsigned count;
    pm32_native_entry_t entries[PM32_REGION_INSNS];
} pm32_native_region_t;

/* Caller-owned compiler scratch, normally in PSRAM (never on core0's
 * restricted native stack). Only the compilation owner may use it. */
typedef struct {
    uint32_t site;
    uint16_t node;
    uint8_t cc;
} pm32_native_fix_t;
/* Out-of-line cold path, emitted after all blocks: a guard's VGA/side
 * exit or a block's budget exit. The hot code keeps only its checks and
 * conditional branches (slot[]), so straight-line x86 stays dense in XIP.
 * A full table falls back to inline emission. For a guarded ALU group,
 * prefix and move identify an optional register ALU and rotate.
 * resume is the memory ALU node index, ret is
 * the offset after the group and remaining includes the ALU. */
#ifndef PM32_COLD_STUBS /* tests: a tiny table exercises the inline fallback */
#define PM32_COLD_STUBS 160u
#endif
#define PM32_COLD_SLOTS 5u
typedef struct {
    const pm32_insn_t *move;    /* guard: VGA-capable instruction or NULL */
    union {
        uint32_t ip;            /* guard or budget exit */
        uint32_t prefix;        /* ALU group: register ALU node or PM32_NO_EDGE */
    };
    uint16_t ret;               /* guard with move: successor of the access */
    uint16_t resume;            /* guard: hot code after the direct pointer */
    uint16_t slot[PM32_COLD_SLOTS];
    uint8_t cc[PM32_COLD_SLOTS];
    uint8_t kind, n, address_bad, bytes, remaining, write;
} pm32_native_cold_t;
typedef struct {
    uint32_t label[PM32_REGION_INSNS];
    pm32_native_fix_t fixes[PM32_REGION_INSNS*2u];
    pm32_native_cold_t cold[PM32_COLD_STUBS];
    /* BL sites of the region's shared code (pm32_native.c SH_*). A full
     * table makes the emitter fall back to inline code. */
    uint16_t call[PM32_COLD_STUBS*4u];
    uint8_t call_kind[PM32_COLD_STUBS*4u];
    uint8_t preds[PM32_REGION_INSNS], leader[PM32_REGION_INSNS], emitted[PM32_REGION_INSNS];
    /* Entries of light-headed blocks, redirected to their entry stubs. */
    uint8_t light_entry[PM32_REGION_INSNS];
    uint16_t block[PM32_BLOCK_INSNS];
} pm32_native_workspace_t;

/* Caller supplies aligned buffers and synchronizes I-cache before use.
 * Failed compilation publishes no entry. Offsets exclude the Thumb bit.
 * All internal branches are relative; external links go through runtime.
 * Source graph remains owned by the caller until publication validation.
 */
/* Root preflight uses exactly the same admission as the native emitter. */
bool pm32_native_supported(const pm32_insn_t *in);
bool pm32_emit_trampoline(uint8_t *buf, uint32_t cap, pm32_trampoline_t *out);
bool pm32_emit_region(uint8_t *buf, uint32_t cap, const pm32_graph_t *g,
                      pm32_native_workspace_t *ws, pm32_native_region_t *out);
/* The cache owns the address-model specialization for the entire chain.
 * Flat blocks omit ES/DS/SS base loads; segmented blocks read live bases. */
bool pm32_emit_region_mode(uint8_t *buf, uint32_t cap, const pm32_graph_t *g,
                           pm32_native_workspace_t *ws, pm32_native_region_t *out,
                           bool segmented);
static inline bool pm32_nonflat(const pm32_runtime_t *rt)
{
    return (rt->x.seg_base[PM32_ES] | rt->x.seg_base[PM32_SS] |
            rt->x.seg_base[PM32_DS]) != 0u;
}
bool pm32_runtime_ready(const pm32_runtime_t *rt);
/* Arithmetic helpers, no guest memory accesses. */
uint32_t pm32_shift_value(pm32_runtime_t *rt, uint32_t dst, uint32_t src, uint32_t ctl);
uint32_t pm32_imul_value(pm32_runtime_t *rt, uint32_t a, uint32_t b, uint32_t width);
/* width | subtract<<8, for 8/16-bit ADC/SBB. */
uint32_t pm32_carry_value(pm32_runtime_t *rt,uint32_t a,uint32_t b,uint32_t ctl);
/* width | F6/F7 group<<8. EAX/EDX supplied in gpr; false is #DE with
 * unchanged registers/flags, delivered by XRIP at the original EIP. */
bool pm32_muldiv_exec(pm32_runtime_t *rt,uint32_t operand,uint32_t ctl);
/* String helper: opcode | bytes<<8 | addr16<<12 | rep<<16 | src_seg<<24.
 * Called with one isolated block debit already made. Returns zero on
 * completion, XLAT_EXIT_BUDGET/SIDE on restart at original EIP. */
uint32_t pm32_string_exec(pm32_runtime_t *rt,uint32_t ctl);
/* Stack group: opcode | bytes<<8 | ENTER level<<16. Live ESP in x.sp;
 * other GPRs in x.gpr. False leaves all guest state and memory intact. */
bool pm32_stack_exec(pm32_runtime_t *rt,uint32_t ctl,uint32_t frame_size);
uint32_t pm32_flags_value(pm32_runtime_t *rt,uint32_t opcode,uint32_t value);
/* Refuse IF/TF transitions before changing flags or consuming the stack. */
bool pm32_popf_value(pm32_runtime_t *rt,uint32_t value);
/* Bit ctl: width | op<<8 | register_index<<10 | address16<<11 | seg<<12. */
uint32_t pm32_bit_value(pm32_runtime_t *rt,uint32_t value,uint32_t bit,uint32_t ctl);
bool pm32_bit_mem(pm32_runtime_t *rt,uint32_t base,uint32_t bit,uint32_t ctl);
uint32_t pm32_arpl_value(pm32_runtime_t *rt,uint32_t selector,uint32_t source);
uint32_t pm32_scan_value(pm32_runtime_t *rt,uint32_t old,uint32_t value,uint32_t reverse);
uint32_t pm32_adjust_value(pm32_runtime_t *rt,uint32_t ax,uint32_t op,uint32_t base);
#endif
