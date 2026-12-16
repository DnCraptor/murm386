/* Native PM32 backend; no RM16 cache/layout changes. */
#include "pm32_native.h"
#include "xlat_internal.h"

#define XOFF(f) ((uint32_t)offsetof(pm32_runtime_t, x.f))
#define POFF(f) ((uint32_t)offsetof(pm32_runtime_t, f))
_Static_assert(offsetof(pm32_runtime_t, x)==0, "shared flag ABI");
_Static_assert(sizeof(pm32_link_t)==8, "native link table ABI");
_Static_assert(sizeof(pm32_runtime_t)<=4096, "runtime offsets fit Thumb-2");
#define NO_LABEL UINT32_MAX

/* Only region-emission helpers downcast e to its enclosing compiler;
 * the separate trampoline emitter does not use those helpers. */
typedef struct {
    arm_emit_t e;
    pm32_native_workspace_t *ws;
    unsigned nf;
    uint16_t pending;   /* fall edge not yet emitted, or PM32_NO_EDGE */
    bool pending_sp; /* R0 holds post-CALL ESP until the next internal head */
    bool segmented;
    bool cold;          /* emitting the out-of-line stubs */
    unsigned ncold;
    unsigned ncall, shared_used;  /* calls of the shared code, kinds used */
} compiler_t;

static void load(arm_emit_t *e, int rd, uint32_t off) { arm_ls_imm(e,LS_LDR,rd,A_R11,off); }
static void store(arm_emit_t *e, int rd, uint32_t off) { arm_ls_imm(e,LS_STR,rd,A_R11,off); }
static void dp(arm_emit_t *e,int op,int s,int rd,int a,int b) { arm_dp_reg(e,op,s,rd,a,b,SH_LSL,0); }
static void cmp(arm_emit_t *e,int a,int b) { dp(e,DP_SUB,1,A_PC,a,b); }
/* All uses here have an encodable immediate except explicit large offsets. */
static void imm(arm_emit_t *e,int op,int s,int rd,int rn,uint32_t v)
{
    if (!arm_dp_imm(e,op,s,rd,rn,v)) e->full=true;
}
static void cmpi(arm_emit_t *e,int r,uint32_t v) { imm(e,DP_SUB,1,A_PC,r,v); }
static bool patch(arm_emit_t *e,uint32_t slot,uint32_t at,int cc)
{
    if (e->full || !arm_patch_branch(e,slot,at,cc)) { e->full=true; return false; }
    return true;
}
static void tail(arm_emit_t *e,uint32_t off)
{
    load(e,A_R12,off); arm_bx(e,A_R12);
}
/* MOVS where the ARM flags are dead (exits, before a call). */
static void movs_k(arm_emit_t *e,int rd,uint32_t v)
{
    if(rd<8&&v<256u) arm_e16(e,(uint16_t)(0x2000u|(unsigned)rd<<8|v));
    else arm_mov32(e,rd,v);
}
static void exit_at(arm_emit_t *e,uint32_t ip,unsigned reason)
{
    movs_k(e,A_R0,ip); store(e,A_R0,XOFF(ip));
    movs_k(e,A_R0,reason); store(e,A_R0,XOFF(exit_kind));
    tail(e,reason==XLAT_EXIT_BRANCH?POFF(dispatch):POFF(leave));
}
static void refund(arm_emit_t *e,unsigned n)
{
    if (!n) return;
    load(e,A_R0,XOFF(budget)); arm_addw(e,A_R0,A_R0,n); store(e,A_R0,XOFF(budget));
}

bool pm32_runtime_ready(const pm32_runtime_t *rt)
{
    return rt && rt->x.mem && rt->x.mem_size && rt->x.mem_size<=0xa0000u &&
        rt->ext_end>=PM32_EXT_BASE && rt->ext_end<=UINT32_MAX-3u &&
        rt->ext_span==rt->ext_end-PM32_EXT_BASE &&
        rt->ext_lim[0]==PM32_LIM(rt->ext_span,1u) && rt->ext_lim[1]==PM32_LIM(rt->ext_span,2u) &&
        rt->ext_lim[2]==PM32_LIM(rt->ext_span,4u) &&
        rt->low_lim[0]==PM32_LIM(rt->x.mem_size,1u) && rt->low_lim[1]==PM32_LIM(rt->x.mem_size,2u) &&
        rt->low_lim[2]==PM32_LIM(rt->x.mem_size,4u) &&
        rt->write_pages && rt->page_count>=((rt->ext_end-1u)>>PM32_PAGE_SHIFT)+1u &&
        rt->links && (rt->dispatch&1u) && (rt->leave&1u) && rt->condition && rt->resolve &&
        rt->x.gpr && rt->x.intr && rt->x.clock && rt->x.wall_deadline &&
        rt->x.budget>0 && !(rt->x.lazy_op&XLAT_LAZY_PENDING) &&
        rt->x.seg_base[PM32_CS]==0 &&
        !(rt->x.eflags&0x20100u) && rt->x.lazy_cf<=1u &&
        (rt->x.lazy_op || rt->x.lazy_cf==(rt->x.eflags&1u));
}

bool pm32_emit_trampoline(uint8_t *buf,uint32_t cap,pm32_trampoline_t *out)
{
    if (!out) return false;
    *out=(pm32_trampoline_t){0};
    if (!buf || ((uintptr_t)buf&3u)) return false;
    arm_emit_t e={.buf=buf,.cap=cap};
    /* entry(rt=r0, live Thumb entry=r1). One frame for the whole chain. */
    arm_push(&e,0x4ff8u); /* r3-r11, LR: 40 B, AAPCS alignment */
    arm_mov(&e,A_R11,A_R0);
    load(&e,A_R12,XOFF(gpr));
    arm_e32(&e,0xe8bcu,0x00f0u); /* LDMIA r12!, {r4-r7} */
    arm_e32(&e,0xe89cu,0x0701u); /* LDMIA r12, {r0,r8-r10} */
    store(&e,A_R0,XOFF(sp)); arm_bx(&e,A_R1);
    const uint32_t leave=e.pos;
    load(&e,A_R12,XOFF(gpr)); load(&e,A_R0,XOFF(sp));
    arm_e32(&e,0xe8acu,0x00f0u); arm_e32(&e,0xe88cu,0x0701u);
    arm_pop(&e,0x8ff8u); /* same frame, return to C */
    const uint32_t dispatch=e.pos;
    load(&e,A_R1,XOFF(ip));
    arm_dp_reg(&e,DP_EOR,0,A_R2,A_R1,A_R1,SH_LSR,8);
    arm_dp_reg(&e,DP_EOR,0,A_R2,A_R2,A_R1,SH_LSR,16);
    imm(&e,DP_AND,0,A_R2,A_R2,PM32_LINK_SLOTS-1u);
    load(&e,A_R3,POFF(links));
    arm_dp_reg(&e,DP_ADD,0,A_R3,A_R3,A_R2,SH_LSL,3);
    arm_ls_imm(&e,LS_LDR,A_R0,A_R3,0); cmp(&e,A_R0,A_R1);
    uint32_t miss=arm_branch_slot(&e);
    arm_ls_imm(&e,LS_LDR,A_R2,A_R3,4); cmpi(&e,A_R2,0);
    uint32_t empty=arm_branch_slot(&e);
    arm_bx(&e,A_R2); /* target checks budget, IRQ and clock before mutation */
    const uint32_t refill=e.pos;
    /* r1 still holds full EIP. AAPCS preserves live r4-r11; a cache
     * lookup/validation on the first edge does not spill guest GPRs. */
    load(&e,A_R12,POFF(link_miss)); cmpi(&e,A_R12,0);
    uint32_t no_callback=arm_branch_slot(&e);
    arm_mov(&e,A_R0,A_R11); arm_blx(&e,A_R12);
    cmpi(&e,A_R0,0); uint32_t no_entry=arm_branch_slot(&e);
    arm_bx(&e,A_R0);
    patch(&e,miss,refill,C_NE); patch(&e,empty,refill,C_EQ);
    patch(&e,no_callback,leave,C_EQ); patch(&e,no_entry,leave,C_EQ);
    if(e.full) return false;
    *out=(pm32_trampoline_t){.entry=0,.dispatch=dispatch,.leave=leave,.size=e.pos};
    return true;
}

static int hostreg(unsigned r) { return r<4u?(int)r+4:(int)r+3; } /* ESP handled separately */
static void getreg(arm_emit_t *e,unsigned reg,unsigned width,int rd)
{
    if(width==8) arm_ubfx(e,rd,hostreg(reg&3u),(reg&4u)?8:0,8);
    else {
        if(reg==4) load(e,rd,XOFF(sp)); else arm_mov(e,rd,hostreg(reg));
        if(width==16) arm_uxth(e,rd,rd);
    }
}
static void putreg(arm_emit_t *e,unsigned reg,unsigned width,int src)
{
    if(width==8) arm_bfi(e,hostreg(reg&3u),src,(reg&4u)?8:0,8);
    else if(reg==4) {
        if(width==16) { load(e,A_R12,XOFF(sp)); arm_bfi(e,A_R12,src,0,16); store(e,A_R12,XOFF(sp)); }
        else store(e,src,XOFF(sp));
    } else if(width==16) arm_bfi(e,hostreg(reg),src,0,16);
    else arm_mov(e,hostreg(reg),src);
}
static int memop(bool write,unsigned w) { return (write?LS_STR:LS_LDR)+(w==8?1:w==16?2:0); }
static void getop(arm_emit_t *e,const pm32_operand_t *o,int rd)
{
    if(o->kind==PM32_REG) getreg(e,o->reg,o->width,rd);
    else if(o->kind==PM32_IMM) arm_mov32(e,rd,o->imm & (o->width==8?0xffu:o->width==16?0xffffu:UINT32_MAX));
    else arm_ls_imm(e,memop(false,o->width),rd,A_LR,0);
}
static void putop(arm_emit_t *e,const pm32_operand_t *o,int src)
{
    if(o->kind==PM32_REG) putreg(e,o->reg,o->width,src);
    else arm_ls_imm(e,memop(true,o->width),src,A_LR,0);
}
static void effective(arm_emit_t *e,const pm32_insn_t *in)
{
    const pm32_ea_t *a=&in->ea;
    if(a->base==PM32_NO_REG && a->index==PM32_NO_REG) {
        /* Absolute: one constant. */
        arm_mov32(e,A_R0,in->addr_width==16?a->disp&0xffffu:a->disp);
        return;
    }
    /* Guest registers other than ESP live in host registers: use them as
     * operands in place, r0 receives the first result. */
    int at;
    if(a->base==PM32_NO_REG) {
        at=a->index==4u?(getreg(e,4u,32,A_R0),A_R0):hostreg(a->index);
        if(a->scale) { arm_lsl(e,A_R0,at,a->scale); at=A_R0; }
    } else {
        at=a->base==4u?(getreg(e,4u,32,A_R0),A_R0):hostreg(a->base);
        if(a->index!=PM32_NO_REG) {
            const int ix=a->index==4u?(getreg(e,4u,32,A_R1),A_R1):hostreg(a->index);
            arm_dp_reg(e,DP_ADD,0,A_R0,at,ix,SH_LSL,a->scale); at=A_R0;
        } else if(a->scale) {
            /* Match XRIP getea32 for a SIB with no index. */
            arm_lsl(e,A_R0,at,a->scale); at=A_R0;
        }
    }
    if(a->disp) { arm_addw(e,A_R0,at,a->disp); at=A_R0; }
    if(in->addr_width==16) { arm_uxth(e,A_R0,at); at=A_R0; }
    if(at!=A_R0) arm_mov(e,A_R0,at);
}
/* Add the dynamic segment base only after all offset arithmetic/wrapping.
 * Keep R3 intact for POP memory. LEA never calls this. */
static void add_segment(arm_emit_t *e,unsigned seg)
{
    if(seg==PM32_FS||seg==PM32_GS) {
        load(e,A_R1,POFF(fs_gs_base)+(seg-PM32_FS)*4u);
        dp(e,DP_ADD,0,A_R0,A_R0,A_R1);
    } else if(((const compiler_t *)e)->segmented && seg<4u && seg!=PM32_CS) {
        load(e,A_R1,XOFF(seg_base)+seg*4u);
        dp(e,DP_ADD,0,A_R0,A_R0,A_R1);
    }
}
/* A checked linear stack address is not an architectural ESP. */
static void stack_offset(arm_emit_t *e)
{
    if(((const compiler_t *)e)->segmented) {
        load(e,A_R1,XOFF(seg_base)+PM32_SS*4u);
        dp(e,DP_SUB,0,A_R0,A_R0,A_R1);
    }
}
static uint32_t segment_base_value(const pm32_runtime_t *rt,unsigned seg)
{
    if(seg<4u) return rt->x.seg_base[seg];
    return seg==PM32_FS||seg==PM32_GS?rt->fs_gs_base[seg-PM32_FS]:0u;
}
/* r0=linear, r3 preserved (e.g. PUSH value). r1/r2/r12/LR scratch.
 * On success LR=direct pointer. On failure guest state is unchanged.
 * Check BOTH pages of the entire access, including wrap at UINT32_MAX.
 */
/* The same scalar emitter is used on direct RAM and on a checked VGA
 * operand staged on the aligned host stack. No duplicate flag semantics. */
static unsigned scalar_body(arm_emit_t *e,const pm32_insn_t *in,bool dead);
/* BOUND uses short-circuit reads, just like XRIP. In VGA even a read is
 * observable: do not touch the upper bound when the lower bound fails. */
static bool vga_bound(pm32_runtime_t *rt,uint32_t at,uint32_t index,unsigned bytes)
{
    const uint32_t lo=rt->vga_read(at,bytes);
    if(bytes==2) {
        if((int16_t)index<(int16_t)lo) return false;
        return (int16_t)index<=(int16_t)rt->vga_read(at+bytes,bytes);
    }
    if((int32_t)index<(int32_t)lo) return false;
    return (int32_t)index<=(int32_t)rt->vga_read(at+bytes,bytes);
}
static bool vga_scalar(unsigned op)
{
    switch(op) {
    case PM32_ALU: case PM32_INCDEC: case PM32_NEG: case PM32_NOT:
    case PM32_SHIFT: case PM32_SHLD: case PM32_SHRD: case PM32_XCHG:
    case PM32_SETCC: case PM32_ARPL: case PM32_SCAN: case PM32_IMUL:
        return true;
    default: return false;
    }
}
/* Shared region code, emitted once after the cold stubs. A cold path
 * reaches it with BL; the halfwords after the BL carry its arguments.
 *   side exit:   BL side;   .hword remaining, ip[15:0], ip[31:16]
 *   budget exit: BL budget; .hword ip[15:0], ip[31:16]
 *   string instruction: r1 = control; BL string; .hword ip[15:0], ip[31:16]
 *     returns to LR + 4 when the helper completed in place
 *   conventional memory, other than 1/2/4 bytes (r0 = linear, r1 = bytes):
 *     BL low_r / low_w
 *     returns to LR with LR = direct pointer (the caller's B resume),
 *     or to LR + 4 on refusal (the caller's VGA arm / side exit).
 * Without a free fixup slot, or in an oversized buffer, everything is
 * emitted inline. */
#ifndef PM32_LIGHT_HEADS
#define PM32_LIGHT_HEADS 1
#endif
#if XLAT_LOG
#define PM32_SHARED_LOW 0
#else
#define PM32_SHARED_LOW 1
#endif
enum { SH_SIDE, SH_BUDGET, SH_LOW_R, SH_LOW_W, SH_VGA_R, SH_VGA_W, SH_VGA_RMW, SH_STRING, SH_ENTRY,
       SH_VGA_RS, SH_VGA_WS, SH_KINDS };
static bool shared_call(arm_emit_t *e,unsigned kind)
{
    compiler_t *c=(compiler_t *)e;
    if(e->full||e->cap>0x10000u||c->ncall>=sizeof(c->ws->call)/sizeof(c->ws->call[0])) return false;
    c->ws->call_kind[c->ncall]=(uint8_t)kind; c->shared_used|=1u<<kind;
    c->ws->call[c->ncall++]=(uint16_t)arm_branch_slot(e);
    return true;
}
static void hword_ip(arm_emit_t *e,uint32_t ip)
{
    arm_e16(e,(uint16_t)ip); arm_e16(e,(uint16_t)(ip>>16));
}
static void side_exit(arm_emit_t *e,uint32_t ip,unsigned remaining)
{
    if(remaining<=0xffffu && shared_call(e,SH_SIDE)) {
        arm_e16(e,(uint16_t)remaining); hword_ip(e,ip);
        return;
    }
    refund(e,remaining); exit_at(e,ip,XLAT_EXIT_SIDE);
}
static void budget_exit(arm_emit_t *e,uint32_t ip)
{
    if(shared_call(e,SH_BUDGET)) { hword_ip(e,ip); return; }
    exit_at(e,ip,XLAT_EXIT_BUDGET);
}
/* r12 = LR - 1: the argument halfwords. ip -> r2. */
static void shared_ip(arm_emit_t *e,unsigned at)
{
    arm_ls_imm(e,LS_LDRH,A_R2,A_R12,at); arm_ls_imm(e,LS_LDRH,A_R0,A_R12,at+2u);
    arm_dp_reg(e,DP_ORR,0,A_R2,A_R2,A_R0,SH_LSL,16);
}
static void page_checks(arm_emit_t *e,unsigned bytes,uint32_t *slot);
static void direct_pointer(arm_emit_t *e);
/* Full block heads and outside entries use the same three checks.
 * Read the budget and IRQ pointer together on the 32-bit ABI. The
 * volatile IRQ byte is still read only after the budget check passes.
 * Cost zero is an entry stub: the body performs its own debit. */
#if XLAT_PM32_POLL_AB
uint8_t pm32_ab_mode;
#endif
typedef struct { uint32_t budget, irq, time; } poll_slots_t;
static inline __attribute__((always_inline)) poll_slots_t emit_poll(arm_emit_t *e,unsigned cost,bool clock_poll)
{
    poll_slots_t slots;
#if XLAT_PM32_POLL_AB
    const bool baseline=pm32_ab_mode==PM32_AB_OLD_POLL;
#else
    const bool baseline=false;
#endif
    const bool pair=!baseline && XOFF(intr)==XOFF(budget)+4u && sizeof(void *)==4u;
    if(pair) {
        _Static_assert(XOFF(budget)%4u==0 && XOFF(budget)<=1020u,"LDRD budget offset");
        arm_e32(e,0xe9dbu,(uint16_t)(0x0100u|XOFF(budget)/4u)); /* LDRD r0,r1,[r11,#budget] */
    } else load(e,A_R0,XOFF(budget));
    if(cost) imm(e,DP_SUB,1,A_R0,A_R0,cost);
    else cmpi(e,A_R0,0);
    slots.budget=arm_branch_slot(e);
    if(!pair) load(e,A_R1,XOFF(intr));
    arm_ls_imm(e,LS_LDRB,A_R1,A_R1,0); cmpi(e,A_R1,0);
    slots.irq=arm_branch_slot(e);
    if(!clock_poll) { slots.time=0; return slots; }
    /* Reproduce both original instruction streams, including the order
     * of the clock and deadline loads. No extra generated branch. */
    load(e,A_R1,XOFF(clock));
    if(!baseline) load(e,A_R2,XOFF(wall_deadline));
    arm_ls_imm(e,LS_LDR,A_R1,A_R1,0);
    if(baseline) load(e,A_R2,XOFF(wall_deadline));
    dp(e,DP_SUB,1,A_R1,A_R1,A_R2);
    slots.time=arm_branch_slot(e);
    return slots;
}
static inline __attribute__((always_inline)) void patch_poll(arm_emit_t *e,poll_slots_t slots,uint32_t target,int budget_cc)
{
    patch(e,slots.budget,target,budget_cc);
    patch(e,slots.irq,target,C_NE);
    patch(e,slots.time,target,C_PL);
}

static void emit_shared(compiler_t *c)
{
    arm_emit_t *e=&c->e;
    uint32_t at[SH_KINDS];
    for(unsigned kind=0;kind<SH_KINDS;kind++) {
        at[kind]=e->pos;
        if(!(c->shared_used>>kind&1u)) continue;
        switch(kind) {
        case SH_LOW_R: case SH_LOW_W: {
            /* r0 = linear, r1 = bytes; r1, r2, r12 scratch, r3 kept.
             * Accepted: LR = direct pointer, return to LR; else LR + 4. */
            arm_mov(e,A_R12,A_LR);
            dp(e,DP_ADD,1,A_R1,A_R0,A_R1);
            const uint32_t wrap=arm_branch_slot(e);
            load(e,A_R2,XOFF(mem_size)); cmp(e,A_R1,A_R2);
            const uint32_t out=arm_branch_slot(e);
            uint32_t page=NO_LABEL;
            if(kind==SH_LOW_W) {
                /* Pages of the first and last byte. */
                load(e,A_R2,POFF(write_pages));
                arm_subw(e,A_R1,A_R1,1u); arm_lsr(e,A_R1,A_R1,PM32_PAGE_SHIFT);
                arm_ls_reg(e,LS_LDRB,A_R1,A_R2,A_R1);
                cmpi(e,A_R1,0); const uint32_t last=arm_branch_slot(e);
                arm_lsr(e,A_R1,A_R0,PM32_PAGE_SHIFT);
                arm_ls_reg(e,LS_LDRB,A_R1,A_R2,A_R1);
                cmpi(e,A_R1,0); page=arm_branch_slot(e);
                direct_pointer(e); arm_bx(e,A_R12);
                patch(e,last,e->pos,C_NE); patch(e,page,e->pos,C_NE);
                page=arm_branch_slot(e);
            } else { direct_pointer(e); arm_bx(e,A_R12); }
            patch(e,wrap,e->pos,C_CS); patch(e,out,e->pos,C_HI);
            if(page!=NO_LABEL) patch(e,page,e->pos,C_AL);
            imm(e,DP_ADD,0,A_R12,A_R12,4u); arm_bx(e,A_R12);
            break;
        }
        case SH_VGA_R: case SH_VGA_W: case SH_VGA_RS: case SH_VGA_WS: {
            /* Read: r0 = linear, r1 = bytes -> r0 = value.
             * Write: r0 = linear, r1 = value, r2 = bytes.
             * Done: return to LR + 4; refused (r0 kept): LR. Admit only
             * the whole A0000..BFFFF span. r3 kept across the call.
             * _RS/_WS: BL is followed by the side-exit halfwords
             * (remaining, ip): done returns past them, refused leaves
             * through SH_SIDE with them. */
            const bool side=kind==SH_VGA_RS||kind==SH_VGA_WS;
            const bool rd=kind==SH_VGA_R||kind==SH_VGA_RS;
            const int nb=rd?A_R1:A_R2;
            imm(e,DP_SUB,0,A_R12,A_R0,0xa0000u);
            dp(e,DP_ADD,1,A_R12,A_R12,nb);
            const uint32_t below=arm_branch_slot(e);
            cmpi(e,A_R12,0x20000u);
            const uint32_t above=arm_branch_slot(e);
            load(e,A_R12,rd?POFF(vga_read):POFF(vga_write)); cmpi(e,A_R12,0);
            const uint32_t missing=arm_branch_slot(e);
            arm_push(e,(uint16_t)(1u<<A_R3|1u<<A_LR));
            arm_blx(e,A_R12);
            arm_pop(e,(uint16_t)(1u<<A_R3|1u<<A_LR));
            imm(e,DP_ADD,0,A_LR,A_LR,side?6u:4u);
            const uint32_t refuse=side?at[SH_SIDE]:e->pos+2u;
            if(!side) arm_bx(e,A_LR);
            patch(e,below,refuse,C_CS); patch(e,above,refuse,C_HI); patch(e,missing,refuse,C_EQ);
            arm_bx(e,A_LR);
            break;
        }
        case SH_VGA_RMW: {
            /* r0 = linear, r1 = bytes -> r0 = linear, r1 = value, return
             * to LR + 4; refused (r0 kept): LR. Both callbacks must exist
             * before the read: the write-back cannot be refused after it. */
            imm(e,DP_SUB,0,A_R12,A_R0,0xa0000u);
            dp(e,DP_ADD,1,A_R12,A_R12,A_R1);
            const uint32_t below=arm_branch_slot(e);
            cmpi(e,A_R12,0x20000u);
            const uint32_t above=arm_branch_slot(e);
            load(e,A_R12,POFF(vga_write)); cmpi(e,A_R12,0);
            const uint32_t no_write=arm_branch_slot(e);
            load(e,A_R12,POFF(vga_read)); cmpi(e,A_R12,0);
            const uint32_t no_read=arm_branch_slot(e);
            arm_push(e,(uint16_t)(1u<<A_R0|1u<<A_R1|1u<<A_R3|1u<<A_LR));
            arm_blx(e,A_R12);
            arm_mov(e,A_R1,A_R0);
            arm_pop(e,(uint16_t)(1u<<A_R0|1u<<A_R2|1u<<A_R3|1u<<A_LR));
            imm(e,DP_ADD,0,A_LR,A_LR,4u);
            patch(e,below,e->pos,C_CS); patch(e,above,e->pos,C_HI);
            patch(e,no_write,e->pos,C_EQ); patch(e,no_read,e->pos,C_EQ);
            arm_bx(e,A_LR);
            break;
        }
        case SH_STRING: {
            /* One AAPCS call for the whole string. EAX, ECX, EDX (port
             * strings), ESI, EDI through the GPR file; EDX is unchanged. */
            static const uint8_t reg[]={A_R4,A_R5,A_R6,A_R9,A_R10}, off[]={0,4,8,24,28};
            load(e,A_R12,XOFF(gpr));
            for(unsigned i=0;i<sizeof(reg);i++) arm_ls_imm(e,LS_STR,reg[i],A_R12,off[i]);
            arm_push(e,(uint16_t)(1u<<A_R3|1u<<A_LR));
            arm_mov(e,A_R0,A_R11);
            arm_mov32(e,A_R12,(uint32_t)(uintptr_t)&pm32_string_exec);
            arm_blx(e,A_R12);
            arm_pop(e,(uint16_t)(1u<<A_R3|1u<<A_LR));
            load(e,A_R12,XOFF(gpr));
            for(unsigned i=0;i<sizeof(reg);i++) if(reg[i]!=A_R6) arm_ls_imm(e,LS_LDR,reg[i],A_R12,off[i]);
            cmpi(e,A_R0,0); const uint32_t exit=arm_branch_slot(e);
            imm(e,DP_ADD,0,A_LR,A_LR,4u); arm_bx(e,A_LR);
            patch(e,exit,e->pos,C_NE);
            store(e,A_R0,XOFF(exit_kind));
            imm(e,DP_SUB,0,A_R12,A_LR,1u); shared_ip(e,0u); store(e,A_R2,XOFF(ip));
            tail(e,POFF(leave));
            break;
        }
        case SH_ENTRY: {
            /* Entry stub of a light block: BL entry; .hword ip_lo, ip_hi;
             * B.W body. The checks of a full head without the debit (the
             * light head debits); refused: the budget exit at ip (SH_BUDGET
             * reads the same halfwords). r0-r2 scratch. */
            const poll_slots_t slots=emit_poll(e,0,true);
            imm(e,DP_ADD,0,A_LR,A_LR,4u); arm_bx(e,A_LR);
            patch_poll(e,slots,at[SH_BUDGET],C_LE);
            break;
        }
        default:
            /* r12 = the argument halfwords. */
            imm(e,DP_SUB,0,A_R12,A_LR,1u);
            if(kind==SH_SIDE) {
                arm_ls_imm(e,LS_LDRH,A_R1,A_R12,0);
                load(e,A_R0,XOFF(budget)); dp(e,DP_ADD,0,A_R0,A_R0,A_R1); store(e,A_R0,XOFF(budget));
                shared_ip(e,2u);
            } else shared_ip(e,0u);
            store(e,A_R2,XOFF(ip));
            arm_mov32(e,A_R0,kind==SH_SIDE?XLAT_EXIT_SIDE:XLAT_EXIT_BUDGET); store(e,A_R0,XOFF(exit_kind));
            tail(e,POFF(leave));
        }
    }
    for(unsigned i=0;i<c->ncall;i++) {
        const uint32_t site=c->ws->call[i];
        if(patch(e,site,at[c->ws->call_kind[i]],C_AL)) e->buf[site+3u]|=0x40u; /* BL */
    }
}
/* Hot half of a guard: direct-address checks only. bad[0..address_bad)
 * are address refusals, the rest code-page refusals. For 1, 2 and 4 bytes
 * the hot path admits both direct ranges, upper memory [1 MiB, ext_end)
 * and conventional memory [0, mem_size), with one unsigned comparison
 * each and no branch between them. Other sizes check only upper memory
 * here; their cold half admits conventional memory and resumes here. */
typedef struct { uint32_t bad[8]; int cc[8]; unsigned n, address_bad; } guard_hot_t;
/* Write: refuse a protected page of the first or last byte (r0 = linear,
 * r1/r2/r12 scratch). Direct bounds already passed: pages < page_count. */
static void page_checks(arm_emit_t *e,unsigned bytes,uint32_t *slot)
{
    /* Flags are dead here (the guard compared, the op sets its own):
     * 16-bit LSRS/ADDS. */
    _Static_assert(PM32_PAGE_SHIFT>0&&PM32_PAGE_SHIFT<32,"LSRS imm5");
    load(e,A_R12,POFF(write_pages));
    arm_e16(e,(uint16_t)(0x0800u|PM32_PAGE_SHIFT<<6|A_R0<<3|A_R2));    /* LSRS r2,r0,#12 */
    arm_ls_reg(e,LS_LDRB,A_R2,A_R12,A_R2);
    if(bytes>1&&bytes<=8u) {
        arm_e16(e,(uint16_t)(0x1c00u|(bytes-1u)<<6|A_R0<<3|A_R1));    /* ADDS r1,r0,#n-1 */
        arm_e16(e,(uint16_t)(0x0800u|PM32_PAGE_SHIFT<<6|A_R1<<3|A_R1)); /* LSRS r1,r1,#12 */
        arm_ls_reg(e,LS_LDRB,A_R1,A_R12,A_R1);
        dp(e,DP_ORR,1,A_R2,A_R2,A_R1);
    } else if(bytes>1) {
        arm_addw(e,A_R1,A_R0,bytes-1u); arm_lsr(e,A_R1,A_R1,PM32_PAGE_SHIFT);
        arm_ls_reg(e,LS_LDRB,A_R1,A_R12,A_R1);
        dp(e,DP_ORR,1,A_R2,A_R2,A_R1);
    } else cmpi(e,A_R2,0);
    *slot=arm_branch_slot(e);
}
/* Both limit loads sit in an IT block: each must be one LDR.W. */
_Static_assert(offsetof(pm32_runtime_t,low_lim)+8u<4096u &&
               offsetof(pm32_runtime_t,ext_lim)+8u<4096u,"guard limits out of LDR.W range");
static bool guard_both(unsigned bytes)
{
    return bytes==1||bytes==2||bytes==4;
}
static void direct_pointer(arm_emit_t *e)
{
    load(e,A_LR,XOFF(mem)); dp(e,DP_ADD,0,A_LR,A_LR,A_R0);
}
static void guard_checks(arm_emit_t *e,unsigned bytes,bool write,guard_hot_t *h,bool r2_base)
{
    uint32_t *bad=h->bad; int *cc=h->cc; unsigned n=0;
#define BAD(c) do { bad[n]=arm_branch_slot(e); cc[n++]=(c); } while(0)
    /* r1 = linear - 1 MiB, below 1 MiB wraps high. Then r1 + bytes:
     * a carry is a wrap (below 1 MiB with the end at or above it, or
     * beyond 4 GiB), above ext_span is out. */
    imm(e,DP_SUB,0,A_R1,A_R0,PM32_EXT_BASE);
    if(guard_both(bytes)) {
        /* offset < span - bytes + 1, else linear < mem_size - bytes + 1
         * (a limit of 0: nothing fits). Below 1 MiB the offset wraps above
         * any ext_lim; at or above it, linear is above any low_lim. */
        const unsigned at=4u*(bytes>>1);
        load(e,A_R2,POFF(ext_lim)+at); cmp(e,A_R1,A_R2);
        arm_e16(e,0xbf24u);             /* ITT CS */
        load(e,A_R2,POFF(low_lim)+at); cmp(e,A_R0,A_R2);
        BAD(C_CS);
    } else {
        imm(e,DP_ADD,1,A_R1,A_R1,bytes); BAD(C_CS);
        load(e,A_R2,POFF(ext_span)); cmp(e,A_R1,A_R2); BAD(C_HI);
    }
    const unsigned address_bad=n;
    if(write) { page_checks(e,bytes,&bad[n]); cc[n++]=C_NE; }
    /* r2_base: r2 = mem, accessed as [r2, r0] (no cold path resumes here). */
    if(r2_base) load(e,A_R2,XOFF(mem)); else direct_pointer(e);
#undef BAD
    h->n=n; h->address_bad=address_bad;
}
static uint32_t guard_ex(arm_emit_t *e,unsigned bytes,bool write,uint32_t ip,unsigned remaining,
                         const pm32_insn_t *move);
static uint32_t guard_mode(arm_emit_t *e,unsigned bytes,bool write,uint32_t ip,unsigned remaining,
                           const pm32_insn_t *move,bool r2_base);
/* Cold half: entered only from the hot branches, with the same register
 * state, so it may sit inline or after the region's blocks. Conventional
 * memory sets LR and branches to *resume (returned for patching). move !=
 * NULL: a MOV-like or nonfaulting scalar instruction may complete using
 * VGA callbacks on a direct-address failure; return a branch to its
 * successor. Code-page refusals NEVER enter that callback path. */
/* Shared VGA arm for a plain read (callback value -> destination) or a
 * plain write (operand -> callback). Emits nothing and returns false when
 * the instruction needs its own sequence or no call slot is free. */
/* A VGA operand of a scalar op (ALU, INC/DEC, shifts...): the operand in
 * an 8-byte host stack slot, LR pointing at it, as on the inline path.
 *   read-modify-write: MOVS r1,#bytes; BL vga_rmw; B refused;
 *     PUSH {r0,r1}; ADD LR,SP,#4; <body>; POP {r0,r1}; MOVS r2,#bytes;
 *     BL vga_w; B.N +4; NOP; B done   (vga_rmw checked both callbacks)
 *   read only: MOVS r1,#bytes; BL vga_r; B refused; MOV r1,r0;
 *     PUSH {r0,r1}; ADD LR,SP,#4; <body>; POP {r0,r1}; B done
 *   write only (SETcc): PUSH; ADD; <body>; POP; MOVS r2; BL vga_w;
 *     B refused (r0 kept; the body only wrote the slot); B done
 * The conditional write-backs (ARPL, SHLD/SHRD) stay inline. */
static bool shared_vga_scalar(arm_emit_t *e,unsigned bytes,bool write,const pm32_insn_t *move,
                              uint32_t *done,uint32_t *refused,uint32_t *resume,
                              uint32_t ip,unsigned remaining)
{
    compiler_t *c=(compiler_t *)e;
    if(move->op==PM32_ARPL||move->op==PM32_SHLD||move->op==PM32_SHRD) return false;
    const bool read=move->op!=PM32_SETCC;
    if(!read&&!write) return false;
    if(read&&!write&&*resume==NO_LABEL) {
        /* Read only: the value in io_value (free outside IO/system
         * callbacks), LR at it, back into the hot body itself. */
        if(e->full||e->cap>0x10000u||c->ncall>=sizeof(c->ws->call)/sizeof(c->ws->call[0])) return false;
        const bool side=PM32_SHARED_LOW&&guard_both(bytes)&&remaining<=0xffffu;
        arm_e16(e,(uint16_t)(0x2100u|bytes));    /* MOVS r1,#bytes */
        if(!shared_call(e,side?SH_VGA_RS:SH_VGA_R)) return false;
        if(side) {
            c->shared_used|=1u<<SH_SIDE;
            arm_e16(e,(uint16_t)remaining); hword_ip(e,ip);
            *refused=NO_LABEL;
        } else *refused=arm_branch_slot(e);
        store(e,A_R0,POFF(io_value));
        arm_addw(e,A_LR,A_R11,POFF(io_value));
        *resume=arm_branch_slot(e);
        *done=NO_LABEL;
        return true;
    }
    if(e->full||e->cap>0x10000u||c->ncall+2u>sizeof(c->ws->call)/sizeof(c->ws->call[0])) return false;
    if(read) {
        arm_e16(e,(uint16_t)(0x2100u|bytes));    /* MOVS r1,#bytes */
        (void)shared_call(e,write?SH_VGA_RMW:SH_VGA_R);
        *refused=arm_branch_slot(e);
        if(!write) arm_mov(e,A_R1,A_R0);
    }
    arm_push(e,0x0003u);
    arm_addw(e,A_LR,A_SP,4);
    (void)scalar_body(e,move,false);
    arm_pop(e,0x0003u);
    if(write) {
        arm_e16(e,(uint16_t)(0x2200u|bytes));    /* MOVS r2,#bytes */
        (void)shared_call(e,SH_VGA_W);
        if(read) { arm_e16(e,0xe000u); arm_e16(e,0xbf00u); } /* B.N LR+4; NOP */
        else *refused=arm_branch_slot(e);
    }
    *done=arm_branch_slot(e);
    return true;
}
/* Plain moves, 1/2/4 bytes: MOVS; BL vga_rs/ws; .hword remaining, ip_lo,
 * ip_hi; [put]; B done. A refusal leaves through SH_SIDE with those
 * halfwords, so the guard needs no separate side exit (*refused stays
 * NO_LABEL). XLAT_LOG keeps the separate exit that records the reason. */
static bool shared_vga(arm_emit_t *e,unsigned bytes,bool write,const pm32_insn_t *move,
                       uint32_t *done,uint32_t *refused,uint32_t *resume,uint32_t ip,unsigned remaining)
{
    compiler_t *c=(compiler_t *)e;
    if(bytes>0xffu) return false;
    if(vga_scalar(move->op))
        return shared_vga_scalar(e,bytes,write,move,done,refused,resume,ip,remaining);
    switch(move->op) {
    case PM32_FPU: case PM32_BOUND: case PM32_POP: case PM32_PUSH: case PM32_CALL_IND:
    case PM32_JMP_IND: case PM32_MULDIV: return false;
    default: break;
    }
    if(e->full||e->cap>0x10000u||c->ncall>=sizeof(c->ws->call)/sizeof(c->ws->call[0])) return false;
    if(write) {
        if(move->op==PM32_SEG_READ)
            arm_ls_imm(e,LS_LDRH,A_R1,A_R11,POFF(segment_selectors)+2u*move->sub);
        else getop(e,&move->b,A_R1);
        arm_e16(e,(uint16_t)(0x2200u|bytes));   /* MOVS r2,#bytes */
    } else arm_e16(e,(uint16_t)(0x2100u|bytes)); /* MOVS r1,#bytes */
    const bool side=PM32_SHARED_LOW&&guard_both(bytes)&&remaining<=0xffffu;
    if(!shared_call(e,side?(write?SH_VGA_WS:SH_VGA_RS):(write?SH_VGA_W:SH_VGA_R))) return false;
    if(side) {
        c->shared_used|=1u<<SH_SIDE;
        arm_e16(e,(uint16_t)remaining); hword_ip(e,ip);
        *refused=NO_LABEL;
    } else *refused=arm_branch_slot(e);
    if(!write) {
        if(move->op==PM32_MOVSX) arm_sbfx(e,A_R0,A_R0,0,move->b.width);
        putop(e,&move->a,A_R0);
    }
    *done=arm_branch_slot(e);
    return true;
}
static uint32_t guard_tail(arm_emit_t *e,unsigned bytes,bool write,uint32_t ip,unsigned remaining,
                           const pm32_insn_t *move,const guard_hot_t *h,uint32_t *resume)
{
    const uint32_t *bad=h->bad; const int *cc=h->cc;
    const unsigned n=h->n, address_bad=h->address_bad;
    for(unsigned i=0;i<address_bad;i++) patch(e,bad[i],e->pos,cc[i]);
    /* Conventional memory: [0, mem_size), the whole access, no wrap; for
     * 1, 2 and 4 bytes the hot half already refused it. XLAT_LOG keeps it
     * inline: the side-exit reason (memory or code page) is only known at
     * the refusing branch. */
    uint32_t low_page=NO_LABEL;
    *resume=NO_LABEL;
    if(!guard_both(bytes)) {
        if(bytes<=0xffu) arm_e16(e,(uint16_t)(0x2100u|bytes)); /* MOVS r1,#bytes */
        else arm_mov32(e,A_R1,bytes);
        if(PM32_SHARED_LOW&&shared_call(e,write?SH_LOW_W:SH_LOW_R)) {
            *resume=arm_branch_slot(e); /* accepted: LR = direct pointer */
        } else {
            dp(e,DP_ADD,1,A_R1,A_R0,A_R1);
            const uint32_t low_wrap=arm_branch_slot(e);
            load(e,A_R2,XOFF(mem_size)); cmp(e,A_R1,A_R2);
            const uint32_t low_out=arm_branch_slot(e);
            if(write) page_checks(e,bytes,&low_page);
            direct_pointer(e);
            *resume=arm_branch_slot(e);
            patch(e,low_wrap,e->pos,C_CS); patch(e,low_out,e->pos,C_HI);
        }
    }
    uint32_t slow_done=NO_LABEL, vga_refused=NO_LABEL;
    const uint32_t vga_start=e->pos;
    const bool resumed=*resume!=NO_LABEL;
    const bool shared=move&&shared_vga(e,bytes,write,move,&slow_done,&vga_refused,resume,ip,remaining);
    if(shared&&vga_refused==NO_LABEL&&(!vga_scalar(move->op)||(!resumed&&*resume!=NO_LABEL))) {
        /* The call exits itself; a protected page is never VGA, so its
         * refusal takes the same call to the same side exit. */
        for(unsigned i=address_bad;i<n;i++) patch(e,bad[i],vga_start,cc[i]);
        return slow_done;
    }
    if(move&&!shared) {
        /* All direct guards have already failed, or a conventional page
         * is protected: mem_size <= A0000h, so that refusal never passes
         * the span check below and code pages stay off the callbacks.
         * Admit only the whole
         * A0000..BFFFF span, never a crossing into RAM/ROM/EMS:
         * r2 = linear - A0000h + bytes, no carry, at most 128 KiB. */
        imm(e,DP_SUB,0,A_R2,A_R0,0xa0000u);
        imm(e,DP_ADD,1,A_R2,A_R2,bytes);
        uint32_t below=arm_branch_slot(e);
        cmpi(e,A_R2,0x20000u);
        uint32_t above=arm_branch_slot(e);
        const bool scalar=vga_scalar(move->op);
        const bool read=scalar?move->op!=PM32_SETCC:!write;
        uint32_t missing_read=NO_LABEL,missing_write=NO_LABEL;
        if(write) {
            load(e,A_R12,POFF(vga_write)); cmpi(e,A_R12,0);
            missing_write=arm_branch_slot(e);
        }
        if(read) {
            load(e,A_R12,POFF(vga_read)); cmpi(e,A_R12,0);
            missing_read=arm_branch_slot(e);
        }
        /* Callback ABI: address, [value,] bytes. AAPCS preserves live
         * x86 registers. RMW validates BOTH callbacks before reading. */
        if(move->op==PM32_FPU) {
            /* fpu_exec2 already uses XRIP's memory callbacks. Keep the
             * checked linear address in R0, not a staged RAM pointer. */
        } else if(move->op==PM32_BOUND) {
            arm_mov(e,A_R1,A_R0); getop(e,&move->a,A_R2);
            arm_mov32(e,A_R3,bytes/2u); arm_mov(e,A_R0,A_R11);
            arm_mov32(e,A_R12,(uint32_t)(uintptr_t)&vga_bound); arm_blx(e,A_R12);
            cmpi(e,A_R0,0); uint32_t ok=arm_branch_slot(e);
            refund(e,remaining-1u); exit_at(e,ip,PM32_EXIT_BR);
            patch(e,ok,e->pos,C_NE);
        } else if(move->op==PM32_POP) {
            /* Popped value in R3. The guest stack has not advanced yet. */
            arm_mov(e,A_R1,A_R3); arm_mov32(e,A_R2,bytes); arm_blx(e,A_R12);
        } else if(move->op==PM32_PUSH||move->op==PM32_CALL_IND||
                  move->op==PM32_JMP_IND||move->op==PM32_MULDIV) {
            if(move->op==PM32_PUSH||move->op==PM32_CALL_IND) {
                /* Preflight the destination stack BEFORE the VGA read.
                 * The nested guard has no bus arm and preserves R3. The
                 * normal stack_write will recheck this same direct span. */
                arm_mov(e,A_R3,A_R0);
                load(e,A_R0,XOFF(sp)); arm_subw(e,A_R0,A_R0,move->width/8u);
                add_segment(e,PM32_SS);
                (void)guard_ex(e,move->width/8u,true,ip,remaining,NULL);
                arm_mov(e,A_R0,A_R3); load(e,A_R12,POFF(vga_read));
            }
            arm_mov32(e,A_R1,bytes); arm_blx(e,A_R12); arm_mov(e,A_R3,A_R0);
        } else if(scalar) {
            /* Eight bytes on host stack: address, operand. No SRAM/heap
             * allocation. LR points to the operand just like direct RAM.
             * All scalar_body forms are nonfaulting and have no exits. */
            arm_push(e,0x0003u);
            if(read) {
                arm_mov32(e,A_R1,bytes); arm_blx(e,A_R12);
                arm_ls_imm(e,LS_STR,A_R0,A_SP,4);
            }
            arm_addw(e,A_LR,A_SP,4);
            (void)scalar_body(e,move,false);
            /* XRIP ARPL only writes on ZF; double-shifts read but do not
             * write at count zero. Ordinary shifts always write back. */
            uint32_t skip=NO_LABEL;
            if(write&&move->op==PM32_ARPL) {
                load(e,A_R2,XOFF(eflags)); imm(e,DP_AND,0,A_R2,A_R2,0x40u);
                cmpi(e,A_R2,0);
            } else if(write&&(move->op==PM32_SHLD||move->op==PM32_SHRD)) {
                getop(e,&move->c,A_R2); imm(e,DP_AND,0,A_R2,A_R2,31u);
                cmpi(e,A_R2,0);
            }
            arm_pop(e,0x0003u);
            if(write) {
                if(move->op==PM32_ARPL||move->op==PM32_SHLD||move->op==PM32_SHRD)
                    skip=arm_branch_slot(e);
                arm_mov32(e,A_R2,bytes); load(e,A_R12,POFF(vga_write));
                arm_blx(e,A_R12);
                if(skip!=NO_LABEL) patch(e,skip,e->pos,C_EQ);
            }
        } else if(write) {
            if(move->op==PM32_SEG_READ)
                arm_ls_imm(e,LS_LDRH,A_R1,A_R11,POFF(segment_selectors)+2u*move->sub);
            else getop(e,&move->b,A_R1);
            arm_mov32(e,A_R2,bytes);
            arm_blx(e,A_R12);
        } else {
            arm_mov32(e,A_R1,bytes); arm_blx(e,A_R12);
            if(move->op==PM32_MOVSX) arm_sbfx(e,A_R0,A_R0,0,move->b.width);
            putop(e,&move->a,A_R0);
        }
        slow_done=arm_branch_slot(e);
        /* Refusals precede the callback, so r0 still holds the address. */
        patch(e,below,e->pos,C_CS); patch(e,above,e->pos,C_HI);
        if(missing_read!=NO_LABEL) patch(e,missing_read,e->pos,C_EQ);
        if(missing_write!=NO_LABEL) patch(e,missing_write,e->pos,C_EQ);
    }
    if(vga_refused!=NO_LABEL) patch(e,vga_refused,e->pos,C_AL);
#if XLAT_LOG
    arm_mov32(e,A_R1,PM32_SIDE_MEMORY);
    const uint32_t reason=arm_branch_slot(e);
    for(unsigned i=address_bad;i<n;i++) patch(e,bad[i],e->pos,cc[i]);
    if(low_page!=NO_LABEL) patch(e,low_page,e->pos,C_NE);
    arm_mov32(e,A_R1,PM32_SIDE_CODE);
    patch(e,reason,e->pos,C_AL);
    store(e,A_R1,POFF(side_kind)); store(e,A_R0,POFF(side_addr));
#else
    for(unsigned i=address_bad;i<n;i++) patch(e,bad[i],e->pos,cc[i]);
    if(low_page!=NO_LABEL) patch(e,low_page,e->pos,C_NE);
#endif
    side_exit(e,ip,remaining);
    return slow_done;
}
#define COLD_GUARD 0u
#define COLD_BUDGET 1u
#define COLD_ROTATE 2u
#define COLD_RELOAD 3u
#define COLD_CALL_BUDGET 4u
#define COLD_TOKEN 0x80000000u
#define COLD_NO_RET UINT16_MAX
/* Region emission only; the cold pass itself and oversized buffers stay
 * inline (stub positions are 16-bit). */
static pm32_native_cold_t *cold_stub(arm_emit_t *e,unsigned kind)
{
    compiler_t *c=(compiler_t *)e;
    if(c->cold||e->full||e->cap>0x10000u||c->ncold>=PM32_COLD_STUBS) return NULL;
    pm32_native_cold_t *s=&c->ws->cold[c->ncold++];
    *s=(pm32_native_cold_t){.ret=COLD_NO_RET,.kind=(uint8_t)kind};
    return s;
}
static uint32_t guard_ex(arm_emit_t *e,unsigned bytes,bool write,uint32_t ip,unsigned remaining,
                         const pm32_insn_t *move)
{
    return guard_mode(e,bytes,write,ip,remaining,move,false);
}
static uint32_t guard_mode(arm_emit_t *e,unsigned bytes,bool write,uint32_t ip,unsigned remaining,
                           const pm32_insn_t *move,bool r2_base)
{
    guard_hot_t h;
    guard_checks(e,bytes,write,&h,r2_base);
    pm32_native_cold_t *s=h.n<=PM32_COLD_SLOTS&&bytes<=UINT8_MAX&&remaining<=UINT8_MAX?
        cold_stub(e,COLD_GUARD):NULL;
    if(s) {
        s->move=move; s->ip=ip; s->n=(uint8_t)h.n; s->address_bad=(uint8_t)h.address_bad;
        s->bytes=(uint8_t)bytes; s->remaining=(uint8_t)remaining; s->write=write;
        s->resume=(uint16_t)e->pos;
        for(unsigned i=0;i<h.n;i++) { s->slot[i]=(uint16_t)h.bad[i]; s->cc[i]=(uint8_t)h.cc[i]; }
        const compiler_t *c=(const compiler_t *)e;
        return move?COLD_TOKEN|(c->ncold-1u):NO_LABEL;
    }
    uint32_t pass=arm_branch_slot(e), resume;
    const uint32_t slow_done=guard_tail(e,bytes,write,ip,remaining,move,&h,&resume);
    patch(e,pass,e->pos,C_AL);
    if(resume!=NO_LABEL) patch(e,resume,e->pos,C_AL);
    return slow_done;
}
/* The successor of a guarded access: where a VGA completion resumes. */
static void join(arm_emit_t *e,uint32_t done)
{
    if(done==NO_LABEL) return;
    if(done&COLD_TOKEN) {
        compiler_t *c=(compiler_t *)e;
        c->ws->cold[done&~COLD_TOKEN].ret=(uint16_t)e->pos;
    } else patch(e,done,e->pos,C_AL);
}
static void guard(arm_emit_t *e,unsigned bytes,bool write,uint32_t ip,unsigned remaining)
{
    (void)guard_ex(e,bytes,write,ip,remaining,NULL);
}

/* No extra runtime checks on the direct RAM path: its original guard
 * leads straight to the original load/store sequence. Only address
 * failures use the out-of-line VGA arm above. */
static void memory_move(arm_emit_t *e,const pm32_insn_t *in,unsigned remaining)
{
    const bool write=in->a.kind==PM32_MEM;
    const unsigned bytes=(write?in->a.width:in->b.width)/8u;
    if(guard_both(bytes)) {
        /* No cold path resumes here: [r2, r0], straight from or into the
         * guest register when it is a whole resident one. */
        const uint32_t done=guard_mode(e,bytes,write,in->ip,remaining,in,true);
        const int ls=memop(write,bytes*8u);
        if(write) {
            int src=A_R1;
            if(in->op==PM32_SEG_READ)
                arm_ls_imm(e,LS_LDRH,A_R1,A_R11,POFF(segment_selectors)+2u*in->sub);
            else if(in->b.kind==PM32_REG&&in->b.width==32&&in->b.reg!=4u) src=hostreg(in->b.reg);
            else getop(e,&in->b,A_R1);
            arm_ls_reg(e,ls,src,A_R2,A_R0);
        } else if(in->a.width==32&&in->a.reg!=4u&&in->op!=PM32_MOVSX) {
            arm_ls_reg(e,ls,hostreg(in->a.reg),A_R2,A_R0); /* MOV, MOVZX */
        } else {
            arm_ls_reg(e,ls,A_R1,A_R2,A_R0);
            if(in->op==PM32_MOVSX) arm_sbfx(e,A_R1,A_R1,0,in->b.width);
            putop(e,&in->a,A_R1);
        }
        join(e,done);
        return;
    }
    const uint32_t done=guard_ex(e,bytes,write,in->ip,remaining,in);
    if(in->op==PM32_SEG_READ)
        arm_ls_imm(e,LS_LDRH,A_R1,A_R11,POFF(segment_selectors)+2u*in->sub);
    else {
        getop(e,&in->b,A_R1);
        if(in->op==PM32_MOVSX) arm_sbfx(e,A_R1,A_R1,0,in->b.width);
    }
    putop(e,&in->a,A_R1);
    join(e,done);
}

/* Lazy arithmetic values match XRIP: result,dst,src shifted to bit31,
 * inverted source for SUB; preserve CF for INC/DEC. No pending flags leave
 * this backend. The last ALU's ARM NZCV remains available for a fused Jcc. */
static void lazy(arm_emit_t *e,unsigned kind,unsigned width,bool keep_cf,int dst,int src)
{
    unsigned sh=32-width, op=(kind<<5)|sh;
    if(!keep_cf) {
        if(kind==FK_LOGIC) arm_mov32(e,A_R12,op);
        else {
            /* Bit 8: CF (ADD: ARM C; SUB: ARM borrow, not C). ARM flags
             * stay intact for a fused Jcc. */
            arm_e16(e,0xbf2cu);             /* ITE CS */
            arm_movw(e,A_R12,kind==FK_ADD?op|0x100u:op);
            arm_movw(e,A_R12,kind==FK_ADD?op:op|0x100u);
        }
        arm_ls_imm(e,LS_STRH,A_R12,A_R11,XOFF(lazy_op));
    } else { arm_mov32(e,A_R12,op); arm_ls_imm(e,LS_STRB,A_R12,A_R11,XOFF(lazy_op)); }
    if(kind==FK_LOGIC) {
        arm_strd(e,A_R1,A_R1,A_R11,XOFF(lazy_result)); store(e,A_R1,XOFF(lazy_src));
    } else {
        arm_strd(e,A_R1,dst,A_R11,XOFF(lazy_result));
        if(kind==FK_SUB) {
            arm_dp_reg(e,DP_ORN,0,A_R12,A_PC,src,sh?SH_LSR:SH_LSL,sh);
            if(sh) arm_lsl(e,A_R12,A_R12,sh);
            store(e,A_R12,XOFF(lazy_src));
        } else store(e,src,XOFF(lazy_src));
    }
}
/* ADC/SBB with 32-bit operands can use ARM C directly; the XRIP lazy
 * overflow/AF formula uses original operands and final result. Narrow
 * carry ops use pm32_carry_value from emit_insn. */
static unsigned alu(arm_emit_t *e,const pm32_insn_t *in,bool dead)
{
    unsigned w=in->a.width, sh=32-w;
    bool inc=in->op==PM32_INCDEC, neg=in->op==PM32_NEG;
    unsigned sub=inc?(in->sub?5u:0u):neg?5u:in->sub;
    bool write=sub!=7u&&sub!=8u;
    /* Whole resident guest registers are used in place (32-bit only: the
     * narrow ones are shifted to bit 31 first). */
    const bool ha=!sh&&in->a.kind==PM32_REG&&in->a.reg!=4u;
    const bool hb=!sh&&!inc&&!neg&&in->b.kind==PM32_REG&&in->b.reg!=4u;
    int ra=A_R2, rb=A_R3;
    if(neg) { arm_mov32(e,A_R2,0); if(ha) rb=hostreg(in->a.reg); else getop(e,&in->a,A_R3); }
    else {
        if(ha) ra=hostreg(in->a.reg); else getop(e,&in->a,A_R2);
        if(inc) arm_mov32(e,A_R3,1);
        else if(hb) rb=hostreg(in->b.reg);
        else getop(e,&in->b,A_R3);
    }
    if(sh) { arm_lsl(e,A_R2,A_R2,sh); arm_lsl(e,A_R3,A_R3,sh); }
    static const uint8_t ops[]={DP_ADD,DP_ORR,DP_ADC,DP_SBC,DP_AND,DP_SUB,DP_EOR,DP_SUB,DP_AND};
    unsigned kind=sub==0||sub==2?FK_ADD:sub==3||sub==5||sub==7?FK_SUB:FK_LOGIC;
    if(sub==2||sub==3) {
        arm_ls_imm(e,LS_LDRB,A_R12,A_R11,XOFF(lazy_cf));
        if(sub==2) cmpi(e,A_R12,1);
        else { arm_mov32(e,A_R1,0); cmp(e,A_R1,A_R12); }
    }
    if(!write&&dead) return 0;
    /* No ARM condition can consume a dead result's flags (return 0).
     * Request the narrow flag-setting forms, except for ADD which also
     * has a narrow non-flag-setting form for high registers. */
    if(dead&&ha) { dp(e,ops[sub],sub!=0,hostreg(in->a.reg),ra,rb); return 0; }
    dp(e,ops[sub],!dead,A_R1,ra,rb);
    if(!dead) lazy(e,kind,w,inc,ra,rb);
    if(write) { if(sh) arm_lsr(e,A_R1,A_R1,sh); putop(e,&in->a,A_R1); }
    return dead?0:inc?4u:kind; /* 4: CF not represented by current ARM C */
}

static uint32_t szp(uint32_t v,unsigned w)
{
    uint32_t p=v&255u; p^=p>>4; p^=p>>2; p^=p>>1;
    return (!v?0x40u:0u)|((v>>(w-1u))&1u)*0x80u|((~p&1u)<<2);
}
/* ctl: count[4:0], op[11:8], width16[12], width8[13]. op 8=SHLD,9=SHRD.
 * The 16-bit double-shift window deliberately matches XRIP. */
uint32_t pm32_shift_value(pm32_runtime_t *rt,uint32_t dst,uint32_t src,uint32_t ctl)
{
    unsigned n=ctl&31u, op=(ctl>>8)&15u, w=ctl&0x2000u?8u:ctl&0x1000u?16u:32u;
    uint32_t mask=w==32?UINT32_MAX:(1u<<w)-1u;
    dst&=mask; src&=mask;
    if(!n) return dst;
    uint32_t f=rt->resolve(&rt->x), c=f&1u, o=(f>>11)&1u, r=dst;
    bool set=true;
    if(op==8||op==9) {
        uint64_t v=op==8?((uint64_t)dst<<32)|(w==16?((uint64_t)src<<16)|src:src):
                         ((uint64_t)src<<32)|(w==16?((uint64_t)src<<16)|dst:dst);
        unsigned bits=w==16?48u:64u;
        if(op==8) { r=(uint32_t)((v<<n)>>(bits-w))&mask; c=(uint32_t)(v>>(bits-n))&1u; }
        else { r=(uint32_t)(v>>n)&mask; c=(uint32_t)(v>>(n-1u))&1u; }
        o=((r^dst)>>(w-1u))&1u;
    } else if(w!=32) {
        /* XRIP masks the count to five bits. Rotates use the operand
         * ring (or operand+CF); even a full revolution updates CF/OF. */
        const unsigned top=w-1u;
        const unsigned rot=n&(w-1u), through=n<=w?n:n%(w+1u);
        const uint64_t ring_mask=(UINT64_C(1)<<(w+1u))-1u;
        switch(op) {
        case 0: r=((dst<<rot)|(dst>>((w-rot)&(w-1u))))&mask; c=r&1u; o=(r>>top)^c; set=false; break;
        case 1: r=((dst>>rot)|(dst<<((w-rot)&(w-1u))))&mask; c=r>>top; o=((r>>top)^(r>>(top-1u)))&1u; set=false; break;
        case 2: { uint64_t v=((uint64_t)dst<<1)|c; v=((v<<through)|(v>>(w+1u-through)))&ring_mask; r=(uint32_t)(v>>1); c=v&1u; o=(r>>top)^c; set=false; break; }
        case 3: { uint64_t v=((uint64_t)c<<w)|dst; v=((v>>through)|(v<<(w+1u-through)))&ring_mask; r=(uint32_t)v&mask; c=(uint32_t)(v>>w); o=((r>>top)^(r>>(top-1u)))&1u; set=false; break; }
        case 4: case 6: r=(dst<<n)&mask; c=n<=w?(dst>>(w-n))&1u:0; o=(r>>top)^c; break;
        case 5: r=dst>>n; c=n<=w?(dst>>(n-1u))&1u:0; o=n==1&&(dst>>top); break;
        case 7: {
            const uint32_t sign=dst>>top;
            c=(dst>>((n<w?n:w)-1u))&1u;
            r=(dst>>n)|(sign?(n>=w?mask:mask^(mask>>n)):0u);
            o=0; break;
        }
        default: return dst; /* never emitted */
        }
    } else {
        /* Original 32-bit path (n=1..31). */
        switch(op) {
        case 0: r=dst<<n|dst>>(32u-n); c=r&1u; o=(r>>31)^c; set=false; break;
        case 1: r=dst>>n|dst<<(32u-n); c=r>>31; o=((r>>31)^(r>>30))&1u; set=false; break;
        case 2: { uint64_t v=((uint64_t)dst<<1)|c, m=UINT64_C(0x1ffffffff); v=((v<<n)|(v>>(33u-n)))&m; r=(uint32_t)(v>>1); c=v&1u; o=(r>>31)^c; set=false; break; }
        case 3: { uint64_t v=((uint64_t)c<<32)|dst, m=UINT64_C(0x1ffffffff); v=((v>>n)|(v<<(33u-n)))&m; r=(uint32_t)v; c=(uint32_t)(v>>32); o=((r>>31)^(r>>30))&1u; set=false; break; }
        case 4: r=dst<<n; c=(dst>>(32u-n))&1u; o=(r>>31)^c; break;
        case 5: r=dst>>n; c=(dst>>(n-1u))&1u; o=n==1&&(dst>>31); break;
        case 7: r=(uint32_t)((int32_t)dst>>n); c=(dst>>(n-1u))&1u; o=0; break;
        default: return dst; /* never emitted */
        }
    }
    rt->x.eflags=(f&~(set?0x8c5u:0x801u))|c|(o<<11)|(set?szp(r,w):0u);
    rt->x.lazy_op=0; rt->x.lazy_cf=(uint8_t)c;
    return r;
}

/* Narrow ADC/SBB: unlike the left-aligned ARM ALU, carry-in must enter
 * bit zero of the guest operand. Keep the full-width fast path unchanged. */
uint32_t pm32_carry_value(pm32_runtime_t *rt,uint32_t a,uint32_t b,uint32_t ctl)
{
    const unsigned w=ctl&255u;
    const bool sub=(ctl&0x100u)!=0;
    const uint32_t mask=(1u<<w)-1u, sign=1u<<(w-1u);
    const uint32_t f=rt->resolve(&rt->x), c=f&1u;
    a&=mask; b&=mask;
    const uint32_t r=(sub?a-b-c:a+b+c)&mask;
    const uint32_t cf=sub?a<b+c:a+b+c>mask;
    const uint32_t of=((sub?(a^b):~(a^b))&(a^r)&sign)!=0;
    rt->x.eflags=(f&~0x8d5u)|szp(r,w)|cf|(of<<11)|((a^b^r)&16u);
    rt->x.lazy_op=0; rt->x.lazy_cf=(uint8_t)cf;
    return r;
}

static uint32_t operand_mask(unsigned w)
{
    return w==32?UINT32_MAX:(1u<<w)-1u;
}
static int64_t signed_operand(uint32_t v,unsigned w)
{
    const uint32_t sign=1u<<(w-1u);
    return (int64_t)(v&operand_mask(w))-(v&sign?(INT64_C(1)<<w):0);
}
/* F6/F7 /4..7. The emitter publishes only EAX and EDX, and reloads
 * them on success. No state change on #DE: XRIP delivers the fault. */
bool pm32_muldiv_exec(pm32_runtime_t *rt,uint32_t operand,uint32_t ctl)
{
    const unsigned w=ctl&255u, op=(ctl>>8)&7u;
    const uint32_t mask=operand_mask(w);
    uint32_t *const g=rt->x.gpr;
    const uint32_t a=g[0]&mask, b=operand&mask;
    uint32_t lo,hi;
    if(op==4||op==5) {
        uint64_t p;
        bool overflow;
        if(op==4) {
            p=(uint64_t)a*b;
            overflow=(p>>w)!=0;
        } else {
            const int64_t product=signed_operand(a,w)*signed_operand(b,w);
            p=(uint64_t)product;
            overflow=product!=signed_operand((uint32_t)p,w);
        }
        lo=(uint32_t)p&mask; hi=(uint32_t)(p>>w)&mask;
        uint32_t f=rt->resolve(&rt->x);
        /* XRIP F6/F7 narrow unsigned MUL also sets SZP. IMUL and the
         * 32-bit forms leave SZP unchanged. AF remains unchanged. */
        if(op==4&&w!=32) f=(f&~0xc4u)|szp(lo,w);
        f=(f&~0x801u)|(overflow?0x801u:0u);
#ifdef XRIP_CLEAR_ZF_ON_MUL
        if(w!=32) f&=~0x40u;
#endif
        rt->x.eflags=f; rt->x.lazy_op=0; rt->x.lazy_cf=(uint8_t)overflow;
    } else {
        const uint64_t dividend=w==8?g[0]&0xffffu:((uint64_t)(g[2]&mask)<<w)|a;
        if(!b) return false;
        if(op==6) {
            /* A quotient fits iff the high half is smaller than divisor. */
            if((dividend>>w)>=b) return false;
            lo=(uint32_t)(dividend/b); hi=(uint32_t)(dividend%b);
        } else {
            const int64_t d=w==32?(int64_t)dividend:
                (int64_t)dividend-((dividend>>(2u*w-1u))?(INT64_C(1)<<(2u*w)):0);
            const int64_t s=signed_operand(b,w);
            if(d==INT64_MIN&&s==-1) return false;
            const int64_t q=d/s;
            if(q<-(INT64_C(1)<<(w-1u))||q>((INT64_C(1)<<(w-1u))-1)) return false;
            lo=(uint32_t)q&mask; hi=(uint32_t)(d%s)&mask;
        }
        /* DIV/IDIV preserve flags (including a pending lazy producer). */
    }
    if(w==8) g[0]=(g[0]&0xffff0000u)|(hi<<8)|lo;
    else { g[0]=(g[0]&~mask)|lo; g[2]=(g[2]&~mask)|hi; }
    return true;
}
uint32_t pm32_imul_value(pm32_runtime_t *rt,uint32_t a,uint32_t b,uint32_t width)
{
    int64_t p=width==16?(int64_t)(int16_t)a*(int16_t)b:(int64_t)(int32_t)a*(int32_t)b;
    bool overflow=width==16?p!=(int16_t)p:p!=(int32_t)p;
    uint32_t f=rt->resolve(&rt->x);
    rt->x.eflags=(f&~0x801u)|(overflow?0x801u:0u);
    rt->x.lazy_op=0; rt->x.lazy_cf=overflow;
    return (uint32_t)p;
}

/* Direct flat-memory string operations. An element is indivisible here:
 * validate every operand before changing memory, registers or flags.
 * The compiler isolates this instruction in a one-instruction block.
 * Refund its initial debit and charge the same REP steps as XRIP, including
 * the zero-count dispatch when repetition did not stop on a comparison. */
static bool string_direct(pm32_runtime_t *rt,uint32_t at,unsigned bytes,bool write)
{
    if(!((at<rt->x.mem_size && bytes<=rt->x.mem_size-at) ||
         (at>=PM32_EXT_BASE && at<rt->ext_end && bytes<=rt->ext_end-at))) {
#if XLAT_LOG
        rt->side_kind=PM32_SIDE_MEMORY; rt->side_addr=at;
#endif
        return false;
    }
    if(write && (rt->write_pages[at>>PM32_PAGE_SHIFT] ||
                 rt->write_pages[(at+bytes-1u)>>PM32_PAGE_SHIFT])) {
#if XLAT_LOG
        rt->side_kind=PM32_SIDE_CODE; rt->side_addr=at;
#endif
        return false;
    }
    return true;
}
/* Validate the complete element without touching a VGA latch. A direct
 * write protected by the JIT map must still refuse, not use the bus. */
static bool string_operand(pm32_runtime_t *rt,uint32_t at,unsigned bytes,bool write,
                           bool allow_vga,bool *vga)
{
    *vga=false;
    if(string_direct(rt,at,bytes,write)) return true;
    if(!allow_vga||at<0xa0000u||at>0xc0000u-bytes||
       (write?!rt->vga_write:!rt->vga_read)) return false;
    *vga=true;
#if XLAT_LOG
    /* A successful bus admission is not a side exit. In particular, a
     * subsequent I/O refusal must not inherit this failed direct check. */
    rt->side_kind=PM32_SIDE_OTHER; rt->side_addr=0;
#endif
    return true;
}
static uint32_t string_read(const uint8_t *p,unsigned bytes)
{
    if(bytes==1) return *p;
    if(bytes==2) { uint16_t v; __builtin_memcpy(&v,p,2); return v; }
    uint32_t v; __builtin_memcpy(&v,p,4); return v;
}
static void string_write(uint8_t *p,unsigned bytes,uint32_t v)
{
    if(bytes==1) *p=(uint8_t)v;
    else if(bytes==2) { const uint16_t w=(uint16_t)v; __builtin_memcpy(p,&w,2); }
    else __builtin_memcpy(p,&v,4);
}
/* BT family: only CF changes (other flags match XRIP's deterministic state).
 * ctl: operand width in 7:0, operation BT/BTS/BTR/BTC in 9:8. */
uint32_t pm32_bit_value(pm32_runtime_t *rt,uint32_t value,uint32_t bit,uint32_t ctl)
{
    const unsigned width=ctl&255u, op=(ctl>>8)&3u;
    const uint32_t mask=1u<<(bit&(width-1u));
    const uint32_t f=rt->resolve(&rt->x);
    rt->x.lazy_cf=(value&mask)!=0;
    rt->x.eflags=(f&~1u)|rt->x.lazy_cf;
    rt->x.lazy_op=0;
    if(op==1) return value|mask;
    if(op==2) return value&~mask;
    if(op==3) return value^mask;
    return value;
}
/* Register bit offsets address a signed bit string in memory. Immediate
 * offsets select only a bit in the original word/dword. Validate the
 * adjusted address before touching flags or guest data. */
bool pm32_bit_mem(pm32_runtime_t *rt,uint32_t base,uint32_t bit,uint32_t ctl)
{
    const unsigned width=ctl&255u, bytes=width/8u, op=(ctl>>8)&3u;
    if(ctl&0x400u) {
        const int32_t offset=width==16?(int16_t)bit:(int32_t)bit;
        base+=(uint32_t)((offset>>(width==16?4:5))*(int32_t)bytes);
    }
    if(ctl&0x800u) base&=0xffffu;
    base+=segment_base_value(rt,(ctl>>12)&7u);
    bool vga=false;
    if(!string_operand(rt,base,bytes,op!=0,rt->vga_read!=NULL,&vga)) return false;
    uint32_t value=vga?rt->vga_read(base,bytes):string_read(rt->x.mem+base,bytes);
    value=pm32_bit_value(rt,value,bit,ctl);
    if(op) {
        if(vga) rt->vga_write(base,value,bytes);
        else string_write(rt->x.mem+base,bytes,value);
    }
    return true;
}
uint32_t pm32_scan_value(pm32_runtime_t *rt,uint32_t old,uint32_t value,uint32_t reverse)
{
    const uint32_t f=rt->resolve(&rt->x);
    rt->x.eflags=(f&~0x40u)|(value?0u:0x40u);
    rt->x.lazy_cf=(uint8_t)(f&1u);
    rt->x.lazy_op=0;
    if(!value) return old;
    return reverse?31u-(unsigned)__builtin_clz(value):(unsigned)__builtin_ctz(value);
}
/* ARPL is legal in the already admitted protected-mode context. Only ZF
 * changes; segment registers and descriptor caches are untouched. */
uint32_t pm32_arpl_value(pm32_runtime_t *rt,uint32_t selector,uint32_t source)
{
    const uint32_t f=rt->resolve(&rt->x);
    const bool raise=(selector&3u)<(source&3u);
    rt->x.eflags=(f&~0x40u)|(raise?0x40u:0u);
    rt->x.lazy_cf=(uint8_t)(f&1u); rt->x.lazy_op=0;
    return raise?(selector&~3u)|(source&3u):selector;
}
/* Decimal/ASCII adjusts follow the current XRIP implementation, including
 * its treatment of undefined flag bits. The emitter handles AAM 0 as #DE. */
uint32_t pm32_adjust_value(pm32_runtime_t *rt,uint32_t ax,uint32_t op,uint32_t base)
{
    ax&=0xffffu; base&=255u;
    if(op==0xd4 && !base) return ax;
    uint32_t f=rt->resolve(&rt->x), al=ax&255u;
    const bool old_cf=(f&1u)!=0, adjust=(al&15u)>9u||(f&16u);
    if(op==0x27 || op==0x2f) {
        const bool high=al>0x99u||old_cf;
        const bool carry=high||(op==0x2f && adjust && al<6u);
        if(adjust) al=(al+(op==0x27?6u:0u-6u))&255u;
        if(high) al=(al+(op==0x27?0x60u:0u-0x60u))&255u;
        ax=(ax&0xff00u)|al;
        f=(f&~0xd5u)|szp(al,8)|(adjust?16u:0u)|(carry?1u:0u);
    } else if(op==0x37 || op==0x3f) {
        if(adjust) ax+=(op==0x37?0x106u:0u-0x106u);
        ax&=0xff0fu;
        f=(f&~17u)|(adjust?17u:0u);
    } else {
        if(op==0xd4) ax=((al/base)<<8)|(al%base);
        else ax=((ax>>8)*base+al)&255u;
        f=(f&~0xc4u)|szp(ax&255u,8);
    }
    rt->x.eflags=f; rt->x.lazy_cf=(uint8_t)(f&1u); rt->x.lazy_op=0;
    return ax;
}
/* Stack operations share the flat direct-memory contract with strings.
 * All accesses are checked before the first mutation. x.sp is the live
 * ESP; the emitter marshals the other seven registers into x.gpr. */
bool pm32_stack_exec(pm32_runtime_t *rt,uint32_t ctl,uint32_t frame_size)
{
    const unsigned op=ctl&255u, bytes=(ctl>>8)&15u, level=(ctl>>16)&31u;
    const uint32_t mask=bytes==2?0xffffu:UINT32_MAX;
    uint32_t *const g=rt->x.gpr;
    const uint32_t old=rt->x.sp, ss_base=rt->x.seg_base[PM32_SS];
    if(op==0x60 || op==0x61) {
        const bool push=op==0x60;
        const uint32_t base=push?old-8u*bytes:old;
        /* The span is at most 32 bytes, so endpoint page tests suffice. */
        if(!string_direct(rt,ss_base+base,8u*bytes,push)) return false;
        for(unsigned i=0;i<8;i++) {
            if(push) string_write(rt->x.mem+(ss_base+base)+(7u-i)*bytes,bytes,i==4?old:g[i]);
            else if(i!=4) g[i]=(g[i]&~mask)|string_read(rt->x.mem+(ss_base+base)+(7u-i)*bytes,bytes);
        }
        rt->x.sp=push?base:old+8u*bytes;
        return true;
    }
    if(op!=0xc8) return false;
    const unsigned slots=level?level+1u:1u;
    const uint32_t base=old-slots*bytes, frame=old-bytes;
    if(!string_direct(rt,ss_base+base,slots*bytes,true)) return false;
    uint32_t bp=g[5];
    /* XRIP's operand-size16 ENTER walks BP (even with a 32-bit stack). */
    for(unsigned i=1;i<level;i++) {
        bp=(bp-bytes)&mask;
        if(!string_direct(rt,ss_base+bp,bytes,false)) return false;
    }
    /* Read the frame chain AFTER earlier pushes: overlapping frames have
     * sequential x86 semantics, not a snapshot of the source words. */
    string_write(rt->x.mem+(ss_base+frame),bytes,g[5]);
    bp=g[5];
    for(unsigned i=1;i<level;i++) {
        bp=(bp-bytes)&mask;
        const uint32_t v=string_read(rt->x.mem+(ss_base+bp),bytes);
        string_write(rt->x.mem+(ss_base+frame-i*bytes),bytes,v);
    }
    if(level) string_write(rt->x.mem+(ss_base+base),bytes,frame);
    g[5]=(g[5]&~mask)|(frame&mask);
    /* Match XRIP: ENTER16 allocates its locals through SP, ENTER32
     * through stack_add (ESP in the admitted PM32 mode). */
    rt->x.sp=(base&~mask)|((base-frame_size)&mask);
    return true;
}

/* makeflagsword() and the five arithmetic flag operations in XRIP. */
uint32_t pm32_flags_value(pm32_runtime_t *rt,uint32_t opcode,uint32_t value)
{
    uint32_t f=rt->resolve(&rt->x);
    switch(opcode) {
    case 0x9c: return 2u|(f&0x7fd5u);
    case 0x9f: return 2u|(f&0xd5u);
    case 0x9e: f=(f&~0xd5u)|(value&0xd5u); break;
    case 0xf5: f^=1u; break;
    case 0xf8: f&=~1u; break;
    case 0xf9: f|=1u; break;
    default: return 0;
    }
    rt->x.eflags=f; rt->x.lazy_op=0; rt->x.lazy_cf=f&1u;
    return 0;
}

bool pm32_popf_value(pm32_runtime_t *rt,uint32_t value)
{
    uint32_t mask=0x7fd5u;
    const unsigned cpl=rt->x.cs&3u, iopl=(rt->x.eflags>>12)&3u;
    if(cpl) mask&=~0x3000u;
    if(cpl>iopl) mask&=~0x200u;
    /* The entry's IRQ source and debug stepping policy are fixed. Refuse
     * changes to IF/TF before resolving flags or consuming the stack. */
    if((rt->x.eflags^value)&mask&0x300u) return false;
    const uint32_t f=rt->resolve(&rt->x);
    rt->x.eflags=(f&~mask)|(value&mask);
    rt->x.lazy_op=0; rt->x.lazy_cf=rt->x.eflags&1u;
    return true;
}

static void string_add(uint32_t *r,uint32_t delta,uint32_t mask)
{
    *r=(*r&~mask)|((*r+delta)&mask);
}
/* ctl: original opcode in bits 7:0, byte size in 11:8,
 * address-size16 in bit 12, repeat prefix in 23:16, source segment in
 * 26:24. Zero means completed; XLAT_EXIT_BUDGET/SIDE means retry at the
 * first prefix. Only EAX, ECX,
 * ESI and EDI are shared with the emitted helper call. */
uint32_t pm32_string_exec(pm32_runtime_t *rt,uint32_t ctl)
{
    const unsigned op=ctl&0xfeu, bytes=(ctl>>8)&15u, rep=(ctl>>16)&255u;
    const uint32_t mask=(ctl&0x1000u)?0xffffu:UINT32_MAX;
    const unsigned width=bytes*8u;
    const uint32_t data_mask=bytes==1?0xffu:bytes==2?0xffffu:UINT32_MAX;
    const uint32_t delta=(rt->x.eflags&0x400u)?0u-bytes:bytes;
    const bool ins=op==0x6cu, outs=op==0x6eu;
    const bool src=outs||op==0xa4||op==0xa6||op==0xac;
    const bool dst=!outs&&op!=0xac;
    const bool write=ins||op==0xa4||op==0xaa;
    const bool compare=op==0xa6||op==0xae;
    const uint32_t src_base=segment_base_value(rt,(ctl>>24)&7u);
    const uint32_t dst_base=rt->x.seg_base[PM32_ES];
    uint32_t *const g=rt->x.gpr;
    ++rt->x.budget; /* undo the isolated block's single debit */
    /* REP MOVSD from RAM into the VGA aperture: whole chunks through the
     * bulk callback, with the same bounds as XRIP (at most 512 dwords
     * per chunk, the budget and IRQ checks between chunks). Anything it
     * refuses takes the per-element path below. */
    const bool bulk=op==0xa4u&&rep&&bytes==4u&&mask==UINT32_MAX&&delta==4u&&rt->vga_copy;
    /* REP MOVS/STOS within directly addressable guest RAM, DF=0, 32-bit
     * addresses: chunks of at most 4 KiB, validated as a whole (direct
     * ranges, write-protected pages: a chunk spans at most two pages),
     * then performed element by element in ascending order exactly as the
     * path below, without its per-element checks; overlapping operands
     * give the same result. A chunk that any check refuses takes the
     * per-element path, which stops at the same element. */
    const bool fast=(op==0xa4u||op==0xaau)&&rep&&mask==UINT32_MAX&&delta==bytes;
    for(;;) {
        if(rt->x.budget<=0||*rt->x.intr||
           (int32_t)(*rt->x.clock-rt->x.wall_deadline)>=0) return XLAT_EXIT_BUDGET;
        if(rep && !(g[1]&mask)) { --rt->x.budget; return 0; }
        if(bulk) {
            const uint32_t si=src_base+g[6], di=dst_base+g[7];
            uint32_t n=g[1];
            if(n>(uint32_t)rt->x.budget) n=(uint32_t)rt->x.budget;
            if(n>512u) n=512u;
            if(n>(0xb0000u-di)/4u) n=(0xb0000u-di)/4u;
            if(di-0xa0000u<0x10000u && !((si|di)&3u) && n>=2u &&
               n<=(UINT32_MAX-g[6])/4u && n<=(UINT32_MAX-g[7])/4u &&
               si>=src_base && di>=dst_base) {
                const uint32_t done=rt->vga_copy(si,di,n*4u)&~3u;
                if(done) {
                    const uint32_t k=done/4u;
                    g[6]+=done; g[7]+=done; g[1]-=k;
                    rt->x.budget-=(int32_t)k;
                    continue;
                }
            }
        }
        if(fast) {
            uint32_t n=g[1];
            if(n>(uint32_t)rt->x.budget) n=(uint32_t)rt->x.budget;
            if(n>4096u/bytes) n=4096u/bytes;
            const uint32_t len=n*bytes, si=src_base+g[6], di=dst_base+g[7];
            if(n>=2u && g[7]<=UINT32_MAX-len && di>=dst_base &&
               (op==0xaau || (g[6]<=UINT32_MAX-len && si>=src_base &&
                              string_direct(rt,si,len,false))) &&
               string_direct(rt,di,len,true)) {
                uint8_t *d=rt->x.mem+di;
                if(op==0xa4u) {
                    const uint8_t *p=rt->x.mem+si;
                    for(uint32_t k=0;k<len;k+=bytes) string_write(d+k,bytes,string_read(p+k,bytes));
                    g[6]+=len;
                } else {
                    const uint32_t v=g[0]&data_mask;
                    for(uint32_t k=0;k<len;k+=bytes) string_write(d+k,bytes,v);
                }
                g[7]+=len; g[1]-=n;
                rt->x.budget-=(int32_t)n;
                continue;
            }
        }
        const uint32_t si=src_base+(g[6]&mask), di=dst_base+(g[7]&mask);
        bool sv=false,dv=false;
        if((src&&!string_operand(rt,si,bytes,false,true,&sv)) ||
           (dst&&!string_operand(rt,di,bytes,write,true,&dv))) return XLAT_EXIT_SIDE;
        /* For VGA OUTS the port adapter owns the read, after preflight.
         * Refusal therefore cannot consume a VGA latch. */
        uint32_t a=src?(sv?(outs?si:rt->vga_read(si,bytes)):
                            string_read(rt->x.mem+si,bytes)):g[0]&data_mask;
        if(ins||outs) {
            const uint32_t io=(g[2]&0xffffu)|(bytes<<16)|(outs?PM32_IO_OUT:0u)|
                              (outs&&sv?PM32_IO_VGA_SRC:0u);
            if(!rt->io||!rt->io(rt,io,a)) return XLAT_EXIT_SIDE;
            if(ins) a=rt->io_value;
        }
        bool equal=false;
        if(write) {
            if(dv) rt->vga_write(di,a,bytes);
            else string_write(rt->x.mem+di,bytes,a);
        }
        else if(op==0xac) g[0]=(g[0]&~data_mask)|a;
        else if(compare) {
            const uint32_t b=dv?rt->vga_read(di,bytes):string_read(rt->x.mem+di,bytes);
            const uint32_t r=(a-b)&data_mask;
            const uint32_t cf=a<b;
            const uint32_t of=(((a^b)&(a^r))>>(width-1u))&1u;
            /* CMP replaces every arithmetic flag; DF/IF and other flags
             * come from the old EFLAGS image even when arithmetic is lazy. */
            rt->x.eflags=(rt->x.eflags&~0x8d5u)|szp(r,width)|cf|
                         (of<<11)|((a^b^r)&16u);
            rt->x.lazy_op=0; rt->x.lazy_cf=(uint8_t)cf;
            equal=a==b;
        }
        if(src) string_add(&g[6],delta,mask);
        if(dst) string_add(&g[7],delta,mask);
        --rt->x.budget;
        if(!rep) return 0;
        string_add(&g[1],UINT32_MAX,mask);
        if(compare && (rep==0xf3u?!equal:equal)) return 0;
    }
}

static void call_helper(arm_emit_t *e,uintptr_t fn,bool mem)
{
    if(mem) arm_push(e,0x4001u); /* preserve direct operand pointer LR, aligned */
    arm_mov(e,A_R0,A_R11); arm_mov32(e,A_R12,(uint32_t)fn); arm_blx(e,A_R12);
    if(mem) { arm_mov(e,A_R1,A_R0); arm_pop(e,0x4001u); }
    else arm_mov(e,A_R1,A_R0);
}
static void condition(arm_emit_t *e,unsigned cc)
{
    arm_mov(e,A_R0,A_R11); movs_k(e,A_R1,cc);
    load(e,A_R12,POFF(condition)); arm_blx(e,A_R12);
}
static unsigned scalar_body(arm_emit_t *e,const pm32_insn_t *in,bool dead)
{
    const bool ma=in->a.kind==PM32_MEM;
    switch(in->op) {
    case PM32_ARPL: {
        getop(e,&in->a,A_R1); getop(e,&in->b,A_R2);
        call_helper(e,(uintptr_t)&pm32_arpl_value,ma);
        /* No destination store when the selector already has sufficient RPL. */
        load(e,A_R2,XOFF(eflags)); imm(e,DP_AND,0,A_R2,A_R2,0x40u);
        cmpi(e,A_R2,0); uint32_t skip=arm_branch_slot(e);
        putop(e,&in->a,A_R1); patch(e,skip,e->pos,C_EQ); break;
    }
    case PM32_XCHG:
        /* As in XRIP, complete the guarded write before changing a GPR
         * that may also participate in the effective address. Guest IRQs
         * only run at instruction boundaries; no asynchronous guest writer. */
        getop(e,&in->a,A_R1); getop(e,&in->b,A_R3); putop(e,&in->a,A_R3); putop(e,&in->b,A_R1); break;
    case PM32_SCAN:
        getop(e,&in->a,A_R1); getop(e,&in->b,A_R2); arm_mov32(e,A_R3,in->sub);
        call_helper(e,(uintptr_t)&pm32_scan_value,false); putop(e,&in->a,A_R1); break;
    case PM32_ALU:
        if((in->sub==2||in->sub==3)&&in->a.width!=32) {
            getop(e,&in->a,A_R1); getop(e,&in->b,A_R2);
            arm_mov32(e,A_R3,in->a.width|(in->sub==3?0x100u:0u));
            call_helper(e,(uintptr_t)&pm32_carry_value,ma);
            putop(e,&in->a,A_R1); break;
        }
        /* fall through */
    case PM32_INCDEC: case PM32_NEG: return alu(e,in,dead);
    case PM32_NOT: getop(e,&in->a,A_R1); dp(e,DP_ORN,0,A_R1,A_PC,A_R1); putop(e,&in->a,A_R1); break;
    case PM32_SHIFT: case PM32_SHLD: case PM32_SHRD: {
        const bool dbl=in->op!=PM32_SHIFT;
        const pm32_operand_t *count=dbl?&in->c:&in->b;
        if(count->kind==PM32_IMM&&!(count->imm&31u)) break;
        getop(e,&in->a,A_R1);
        if(dbl) getop(e,&in->b,A_R2); else arm_mov32(e,A_R2,0);
        getop(e,count,A_R3); imm(e,DP_AND,0,A_R3,A_R3,31u);
        imm(e,DP_ORR,0,A_R3,A_R3,((dbl?(in->op==PM32_SHLD?8u:9u):in->sub)<<8)|
            (in->a.width==8?0x2000u:in->a.width==16?0x1000u:0u));
        call_helper(e,(uintptr_t)&pm32_shift_value,ma); putop(e,&in->a,A_R1); break;
    }
    case PM32_IMUL:
        if(in->c.kind!=PM32_NONE) { getop(e,&in->b,A_R1); getop(e,&in->c,A_R2); }
        else { getop(e,&in->a,A_R1); getop(e,&in->b,A_R2); }
        arm_mov32(e,A_R3,in->a.width); call_helper(e,(uintptr_t)&pm32_imul_value,false); putop(e,&in->a,A_R1); break;
    case PM32_SETCC:
        if(ma) arm_push(e,0x4001u);
        condition(e,in->sub); arm_mov(e,A_R1,A_R0);
        if(ma) arm_pop(e,0x4001u);
        putop(e,&in->a,A_R1); break;
    default: e->full=true; break;
    }
    return 0;
}

static bool is_control(unsigned op)
{
    return op==PM32_JMP||op==PM32_JCC||op==PM32_LOOP||op==PM32_CALL||op==PM32_CALL_IND||op==PM32_JMP_IND||op==PM32_RET||op==PM32_FAR||op==PM32_TRAP;
}
static bool supported(const pm32_insn_t *in)
{
    if(in->op==PM32_STRING) return true;
    if(in->rep) return false;
    switch(in->op) {
    case PM32_SEG_READ: case PM32_SEG_PUSH: return in->sub<=PM32_GS;
    case PM32_SEG_LOAD: case PM32_SEG_POP: case PM32_SEG_PTR:
        return in->sub<=PM32_GS&&in->sub!=PM32_CS;
    case PM32_SYS_QUERY: case PM32_SYS_READ: case PM32_SYS_LOAD:
    case PM32_SYS_TABLE: case PM32_SYS_CLTS:
    case PM32_SALC: case PM32_FAR: case PM32_TRAP:
    case PM32_ARPL: case PM32_FPU: case PM32_IO: case PM32_IF: return true;
    case PM32_ADJUST:
    case PM32_XCHG: case PM32_BIT: case PM32_SCAN: case PM32_XLAT: case PM32_BOUND:
    case PM32_MOV: case PM32_LEA: case PM32_MOVZX: case PM32_MOVSX:
    case PM32_INCDEC: case PM32_NOT: case PM32_NEG: case PM32_NOP:
    case PM32_JMP: case PM32_JCC: case PM32_LOOP: case PM32_CALL: case PM32_RET:
    case PM32_JMP_IND: case PM32_CALL_IND: case PM32_PUSH: case PM32_LEAVE:
    case PM32_SETCC: case PM32_CBW: case PM32_CWD: case PM32_CLD: case PM32_STD:
    case PM32_IMUL: case PM32_SHLD: case PM32_SHRD:
    case PM32_ALU: case PM32_SHIFT: case PM32_MULDIV:
    case PM32_STACK: case PM32_FLAGS: case PM32_POP: return true;
    default: return false;
    }
}

bool pm32_native_supported(const pm32_insn_t *in)
{
    return supported(in);
}
static void edge_cc(compiler_t *c,uint16_t node,int cc)
{
    if(c->nf<sizeof(c->ws->fixes)/sizeof(c->ws->fixes[0])) c->ws->fixes[c->nf++]=(pm32_native_fix_t){arm_branch_slot(&c->e),node,(uint8_t)cc};
    else c->e.full=true;
}
static void edge(compiler_t *c,uint16_t node,uint32_t ip)
{
    if(node==PM32_NO_EDGE) exit_at(&c->e,ip,XLAT_EXIT_BRANCH);
    else edge_cc(c,node,C_AL);
}
/* The last edge of a block: deferred, so that the layout can place its
 * target next and drop the branch (flush_fall emits it otherwise). */
static void fall_edge(compiler_t *c,uint16_t node,uint32_t ip)
{
    if(node==PM32_NO_EDGE) exit_at(&c->e,ip,XLAT_EXIT_BRANCH);
    else c->pending=node;
}
static void flush_fall(compiler_t *c,uint16_t next)
{
    if(c->pending!=PM32_NO_EDGE&&c->pending!=next) edge_cc(c,c->pending,C_AL);
    c->pending=PM32_NO_EDGE;
}
static void dynamic_edge(arm_emit_t *e,int v)
{
    store(e,v,XOFF(ip)); arm_mov32(e,A_R0,XLAT_EXIT_BRANCH); store(e,A_R0,XOFF(exit_kind)); tail(e,POFF(dispatch));
}
static void begin_block(arm_emit_t *e,uint32_t ip,unsigned cost,bool local_leaf)
{
    pm32_native_cold_t *s=cold_stub(e,COLD_BUDGET);
    if(local_leaf&&s) {
        /* Keep the exact budget boundary at CALL even in limited mode.
         * With no cold slot available, use the full inline checks below. */
        load(e,A_R0,XOFF(budget)); imm(e,DP_SUB,1,A_R0,A_R0,cost);
        s->ip=ip; s->n=1;
        s->slot[0]=(uint16_t)arm_branch_slot(e); s->cc[0]=C_LT;
        store(e,A_R0,XOFF(budget));
        return;
    }
    const poll_slots_t slots=emit_poll(e,cost,true);
    store(e,A_R0,XOFF(budget));
    if(s) {
        s->ip=ip; s->n=3;
        s->slot[0]=(uint16_t)slots.budget; s->cc[0]=C_LT;
        s->slot[1]=(uint16_t)slots.irq; s->cc[1]=C_NE;
        s->slot[2]=(uint16_t)slots.time; s->cc[2]=C_PL;
        return;
    }
    uint32_t run=arm_branch_slot(e);
    patch_poll(e,slots,e->pos,C_LT);
    exit_at(e,ip,XLAT_EXIT_BUDGET); patch(e,run,e->pos,C_AL);
}
/* A local CALL already pushed the return EIP to checked RAM. A short
 * register-only leaf cannot change that slot or ESP. Limit duplication
 * to three instructions plus a plain RET. Keep any helper or memory
 * operand on the normal path. */
static bool register_leaf(const pm32_graph_t *g,const uint16_t *block,unsigned n,
                          const pm32_node_t *call)
{
    if(n>4||call->insn.width!=32||call->fall==PM32_NO_EDGE) return false;
    const pm32_node_t *ret=&g->nodes[block[n-1]];
    if(ret->insn.op!=PM32_RET||ret->insn.width!=32||ret->insn.a.imm||
       ret->taken!=call->fall) return false;
    for(unsigned j=0;j+1<n;j++) {
        const pm32_insn_t *in=&g->nodes[block[j]].insn;
        if(in->op==PM32_NOP) continue;
        if(in->a.kind!=PM32_REG||in->a.reg==4||in->a.width!=32||
           in->b.kind==PM32_MEM) return false;
        switch(in->op) {
        case PM32_MOV: case PM32_ALU: case PM32_INCDEC: case PM32_NOT: case PM32_NEG: break;
        default: return false;
        }
    }
    return true;
}
/* A block whose only predecessor is a branch or a straight fall inside
 * the region: any cycle through it also passes a block with two or more
 * predecessors (or the root), whose head checks IRQ and clock. It only
 * debits its cost (in limited mode the budget may go negative by at most
 * one acyclic path; the next full head exits). Exported entries use a
 * cold stub (entry_stub) or a separate checked copy, so an outside
 * entry cannot bypass them. Return sites (CALL falls), strings and the
 * root keep full heads, being re-entered from outside most often. */
typedef enum { HEAD_FULL, HEAD_LIGHT, HEAD_LEAF, HEAD_REGISTER_LEAF, HEAD_RETURN_IRQ } head_kind_t;
static bool light_candidate(const pm32_graph_t *g,const pm32_native_workspace_t *ws,unsigned i)
{
    return PM32_LIGHT_HEADS&&i&&ws->preds[i]==1&&g->nodes[i].insn.op!=PM32_STRING;
}
#if XLAT_PM32_POLL_AB
/* Keep the original budget and IRQ branches. Only the internal
 * edge can omit the clock. A full cold table uses a full inline poll. */
static void return_irq_block(arm_emit_t *e,uint32_t ip,unsigned cost)
{
    pm32_native_cold_t *s=cold_stub(e,COLD_BUDGET);
    if(!s) { begin_block(e,ip,cost,false); return; }
    const poll_slots_t slots=emit_poll(e,cost,false);
    store(e,A_R0,XOFF(budget));
    s->ip=ip; s->n=2;
    s->slot[0]=(uint16_t)slots.budget; s->cc[0]=C_LT;
    s->slot[1]=(uint16_t)slots.irq; s->cc[1]=C_NE;
}
/* A two-instruction counter tail after a local register leaf may
 * postpone time (B and C) and IRQ (B only) until the loop head
 * (taken) or the dispatcher (fall). Both paths still check the budget
 * at the return EIP. An independent entry must use the full stub. */
static bool short_return(const pm32_graph_t *g,const pm32_native_workspace_t *ws,
                         unsigned i,unsigned n)
{
    if(!PM32_LIGHT_HEADS||!i||n!=2||ws->preds[i]!=2) return false;
    const pm32_insn_t *op=&g->nodes[i].insn;
    const pm32_node_t *j=&g->nodes[ws->block[1]];
    if(op->op!=PM32_INCDEC||op->a.kind!=PM32_REG||op->a.width!=32||op->a.reg==4||
       j->insn.op!=PM32_JCC||(j->insn.sub!=4&&j->insn.sub!=5)||
       j->fall!=PM32_NO_EDGE||j->taken==PM32_NO_EDGE||j->insn.target>=op->ip)
        return false;
    /* A root or a join with a Jcc predecessor cannot itself be a
     * CALL/RET return site with exactly two incoming edges. */
    if(j->taken&&ws->preds[j->taken]<2) return false;
    for(unsigned k=0;k<g->count;k++) {
        const pm32_node_t *call=&g->nodes[k];
        if(call->insn.op!=PM32_CALL||call->fall!=i) continue;
        uint16_t leaf[4], at=call->taken;
        for(unsigned m=0;m<4&&at!=PM32_NO_EDGE;m++) {
            if(!at||ws->preds[at]!=1) return false;
            leaf[m]=at;
            if(g->nodes[at].insn.op==PM32_RET)
                return register_leaf(g,leaf,m+1u,call);
            at=g->nodes[at].fall;
        }
        return false;
    }
    return false;
}
#endif
static head_kind_t block_head(const pm32_graph_t *g,const pm32_native_workspace_t *ws,unsigned i,unsigned n)
{
#if XLAT_PM32_POLL_AB
    if((pm32_ab_mode==PM32_AB_RETURN||pm32_ab_mode==PM32_AB_RETURN_IRQ)&&short_return(g,ws,i,n))
        return pm32_ab_mode==PM32_AB_RETURN ? HEAD_LEAF : HEAD_RETURN_IRQ;
#endif
    if(!light_candidate(g,ws,i)) return HEAD_FULL;
    for(unsigned k=0;k<g->count;k++) {
        const pm32_node_t *p=&g->nodes[k];
        if(p->taken!=i&&p->fall!=i) continue;
        if(!supported(&p->insn)) return HEAD_FULL;
        const unsigned op=p->insn.op;
        if(op==PM32_JCC||op==PM32_LOOP) return HEAD_LIGHT;
        if(p->taken==i) {
            /* Only local_leaf in pm32_decode.c adds a CALL edge. Poll
             * IRQ/time after at most eight straight-line instructions
             * including RET. CALL.fall + RET.taken keep that head full. */
            if(op==PM32_CALL) return register_leaf(g,ws->block,n,p)?HEAD_REGISTER_LEAF:HEAD_LEAF;
            return op==PM32_JMP?HEAD_LIGHT:HEAD_FULL;
        }
        return is_control(op)?HEAD_FULL:HEAD_LIGHT;
    }
    return HEAD_FULL;
}
/* Outside entry of a light block (cold area): the IRQ/clock/budget checks
 * of a full head, then the block's own debit. Same entry semantics as a
 * full head, 12 bytes instead of 32 more in the hot path. */
static void entry_stub(compiler_t *c,uint32_t ip,uint32_t body)
{
    arm_emit_t *e=&c->e;
    if(shared_call(e,SH_ENTRY)) {
        c->shared_used|=1u<<SH_BUDGET;
        hword_ip(e,ip);
        patch(e,arm_branch_slot(e),body,C_AL);
        return;
    }
    const poll_slots_t slots=emit_poll(e,0,true);
    patch(e,arm_branch_slot(e),body,C_AL);
    patch_poll(e,slots,e->pos,C_LE);
    exit_at(e,ip,XLAT_EXIT_BUDGET);
}
static void light_block(arm_emit_t *e,unsigned cost)
{
    load(e,A_R0,XOFF(budget)); imm(e,DP_SUB,1,A_R0,A_R0,cost); store(e,A_R0,XOFF(budget));
}
static unsigned emit_insn(compiler_t *c,const pm32_node_t *node,unsigned left,unsigned prev,bool dead);
/* After every block: the rare paths, in recording order. Each one is
 * entered by a conditional branch from hot code with unchanged state. */
static void emit_cold(compiler_t *c,const pm32_graph_t *g)
{
    arm_emit_t *e=&c->e;
    c->cold=true;
    for(unsigned i=0;i<c->ncold&&!e->full;i++) {
        const pm32_native_cold_t *s=&c->ws->cold[i];
        if(s->kind==COLD_BUDGET||s->kind==COLD_CALL_BUDGET) {
            for(unsigned k=0;k<s->n;k++) patch(e,s->slot[k],e->pos,s->cc[k]);
            if(s->kind==COLD_CALL_BUDGET) store(e,A_R0,XOFF(sp));
            budget_exit(e,s->ip);
            continue;
        }
        if(s->kind==COLD_ROTATE||s->kind==COLD_RELOAD) {
            /* Replay the original operations on a failed RAM check. VGA
             * must perform the second read, including its latch effects. */
            for(unsigned k=0;k<s->n;k++) patch(e,s->slot[k],e->pos,s->cc[k]);
            if(s->prefix!=PM32_NO_EDGE) alu(e,&g->nodes[s->prefix].insn,false);
            if(s->move) scalar_body(e,s->move,false);
            const pm32_node_t *alu_node=&g->nodes[s->resume];
            emit_insn(c,alu_node,s->remaining,0,false);
            if(s->kind==COLD_RELOAD)
                emit_insn(c,&g->nodes[alu_node->fall],s->remaining-1u,0,false);
            patch(e,arm_branch_slot(e),s->ret,C_AL);
            continue;
        }
        guard_hot_t h={.n=s->n,.address_bad=s->address_bad};
        for(unsigned k=0;k<s->n;k++) { h.bad[k]=s->slot[k]; h.cc[k]=s->cc[k]; }
        uint32_t resume;
        const uint32_t done=guard_tail(e,s->bytes,s->write!=0,s->ip,s->remaining,s->move,&h,&resume);
        if(resume!=NO_LABEL) patch(e,resume,s->resume,C_AL);
        if(done==NO_LABEL) continue;
        if(s->ret==COLD_NO_RET) e->full=true; /* a caller lost its successor */
        else patch(e,done,s->ret,C_AL);
    }
}
static void stack_push(arm_emit_t *e,unsigned width,uint32_t ip,unsigned left)
{
    /* R3=value, including original ESP in PUSH ESP. Guard preserves R3. */
    load(e,A_R0,XOFF(sp)); arm_subw(e,A_R0,A_R0,width/8u); add_segment(e,PM32_SS); guard(e,width/8u,true,ip,left);
    arm_ls_imm(e,memop(true,width),A_R3,A_LR,0); stack_offset(e);
}
static void stack_write(arm_emit_t *e,unsigned width,uint32_t ip,unsigned left)
{
    stack_push(e,width,ip,left);
    store(e,A_R0,XOFF(sp));
}
static void stack_read(arm_emit_t *e,unsigned width,uint32_t ip,unsigned left,bool leave)
{
    if(leave) arm_mov(e,A_R0,A_R8); else load(e,A_R0,XOFF(sp));
    add_segment(e,PM32_SS); guard(e,width/8u,false,ip,left); arm_ls_imm(e,memop(false,width),A_R3,A_LR,0);
    stack_offset(e); arm_addw(e,A_R0,A_R0,width/8u); store(e,A_R0,XOFF(sp));
}
/* Consecutive 32-bit register/immediate PUSHes or register POPs share a
 * checked stack span. No guest mutation until the entire span is admitted.
 * ESP as operand, memory operands and mixed widths retain scalar semantics.
 * A rejected span exits at its first instruction with all remaining credit
 * refunded; XRIP executes the original instructions and their faults. */
static bool simple_stack(const pm32_insn_t *in,unsigned op)
{
    return in->op==op && in->width==32u && in->a.width==32u &&
           ((in->a.kind==PM32_REG && in->a.reg!=4u) ||
            (op==PM32_PUSH && in->a.kind==PM32_IMM));
}
static unsigned stack_group(arm_emit_t *e,const pm32_graph_t *g,
                            const uint16_t *block,unsigned at,unsigned n)
{
    const pm32_insn_t *first=&g->nodes[block[at]].insn;
    const unsigned op=first->op;
    if((op!=PM32_PUSH&&op!=PM32_POP)||!simple_stack(first,op)) return 0;
    unsigned k=1;
    while(at+k<n && simple_stack(&g->nodes[block[at+k]].insn,op)) ++k;
    if(k<2) return 0;
    const bool push=op==PM32_PUSH;
    const unsigned bytes=k*4u; /* <= PM32_BLOCK_INSNS*4, at most two pages */
    load(e,A_R0,XOFF(sp));
    if(push) arm_subw(e,A_R0,A_R0,bytes);
    add_segment(e,PM32_SS);
    guard(e,bytes,push,first->ip,n-at);
    for(unsigned j=0;j<k;j++) {
        const pm32_operand_t *a=&g->nodes[block[at+j]].insn.a;
        if(push) {
            int r=A_R3;
            if(a->kind==PM32_REG) r=hostreg(a->reg);
            else arm_mov32(e,r,a->imm);
            arm_ls_imm(e,LS_STR,r,A_LR,(k-1u-j)*4u);
        } else arm_ls_imm(e,LS_LDR,hostreg(a->reg),A_LR,j*4u);
    }
    stack_offset(e);
    if(!push) arm_addw(e,A_R0,A_R0,bytes);
    store(e,A_R0,XOFF(sp));
    return k;
}
/* Direct ARM condition when a preceding producer is in the same basic block.
 * Any condition not expressible by one NZCV test uses shared XRIP helper. */
static int fused(unsigned cc,unsigned kind)
{
    if(!kind) return -1;
    if(cc==4||cc==5) return cc==4?C_EQ:C_NE;
    if(cc==8||cc==9) return cc==8?C_MI:C_PL;
    if(kind==FK_LOGIC) {
        if(cc==6||cc==7) return cc==6?C_EQ:C_NE;
        if(cc==12||cc==13) return cc==12?C_MI:C_PL;
        return -1;
    }
    if(cc<=1) return cc==0?C_VS:C_VC;
    if(cc==2||cc==3) { if(kind==4) return -1; return (cc==2)==(kind==FK_ADD)?C_CS:C_CC; }
    if((cc==6||cc==7)&&kind==FK_SUB) return cc==6?C_LS:C_HI;
    if(cc>=12) return cc==12?C_LT:cc==13?C_GE:cc==14?C_LE:C_GT;
    return -1;
}

static void pop_memory(arm_emit_t *e,const pm32_insn_t *in,unsigned left)
{
    const unsigned bytes=in->width/8u;
    const pm32_ea_t *a=&in->ea;
    load(e,A_R0,XOFF(sp)); add_segment(e,PM32_SS); guard(e,bytes,false,in->ip,left);
    arm_ls_imm(e,memop(false,in->width),A_R3,A_LR,0);
    /* R3 keeps the popped value. Compute the destination using post-pop
     * ESP, but do not publish ESP until its write guard passes. Match
     * XRIP getea32/fix_pop_ea for the no-index SIB scaling case. */
    if(in->addr_width==32 && a->index==PM32_NO_REG && a->scale && a->base!=PM32_NO_REG) {
        getreg(e,a->base,32,A_R0);
        if(a->base==4) arm_addw(e,A_R0,A_R0,bytes);
        arm_lsl(e,A_R0,A_R0,a->scale);
        if(a->disp) arm_addw(e,A_R0,A_R0,a->disp);
    } else {
        effective(e,in);
        if(a->base==4) arm_addw(e,A_R0,A_R0,bytes);
    }
    add_segment(e,a->seg);
    const uint32_t done=guard_ex(e,bytes,true,in->ip,left,in);
    arm_ls_imm(e,memop(true,in->width),A_R3,A_LR,0);
    join(e,done);
    load(e,A_R0,XOFF(sp)); arm_addw(e,A_R0,A_R0,bytes); store(e,A_R0,XOFF(sp));
}

/* R2 carries a selector or table address. A saved LR/offset survives the
 * callback, but never remains on the host stack across a refusal/exit. */
static void system_call(arm_emit_t *e,const pm32_insn_t *in,unsigned left,unsigned ctl,uint16_t save)
{
    load(e,A_R12,POFF(system)); cmpi(e,A_R12,0); uint32_t missing=arm_branch_slot(e);
    if(save) arm_push(e,save);
    arm_mov32(e,A_R1,ctl); arm_mov(e,A_R0,A_R11); arm_blx(e,A_R12);
    if(save) arm_pop(e,save);
    cmpi(e,A_R0,0); uint32_t ok=arm_branch_slot(e);
    patch(e,missing,e->pos,C_EQ);
    refund(e,left); exit_at(e,in->ip,XLAT_EXIT_SIDE);
    patch(e,ok,e->pos,C_NE);
}
static bool system_insn(arm_emit_t *e,const pm32_insn_t *in,unsigned left)
{
    const unsigned op=in->op, bytes=in->width/8u;
    unsigned ctl=in->sub|(in->width==16?PM32_SYS_OP16:0u);
    if(in->sub>=PM32_SYS_CR_READ&&in->sub<=PM32_SYS_DR_WRITE &&
       (op==PM32_SYS_READ||op==PM32_SYS_LOAD))
        ctl|=in->b.imm<<PM32_SYS_REG_SHIFT;
    switch(op) {
    case PM32_SEG_LOAD: case PM32_SEG_POP: case PM32_SEG_PTR:
        if(op==PM32_SEG_POP) {
            load(e,A_R0,XOFF(sp)); add_segment(e,PM32_SS); guard(e,bytes,false,in->ip,left);
            arm_ls_imm(e,LS_LDRH,A_R2,A_LR,0);
        } else if(op==PM32_SEG_PTR) {
            effective(e,in); add_segment(e,in->ea.seg);
            guard(e,bytes+2u,false,in->ip,left);
            arm_ls_imm(e,memop(false,in->width),A_R3,A_LR,0);
            arm_ls_imm(e,LS_LDRH,A_R2,A_LR,bytes);
        } else {
            if(in->a.kind==PM32_MEM) {
                effective(e,in); add_segment(e,in->ea.seg); guard(e,2,false,in->ip,left);
            }
            getop(e,&in->a,A_R2);
        }
        if(in->sub==PM32_SS) ctl|=PM32_SYS_SHADOW;
        system_call(e,in,left,ctl,op==PM32_SEG_PTR?0x000cu:0u);
        if(op==PM32_SEG_POP) {
            load(e,A_R1,XOFF(sp)); arm_addw(e,A_R1,A_R1,bytes); store(e,A_R1,XOFF(sp));
        } else if(op==PM32_SEG_PTR) putop(e,&in->a,A_R3);
        /* All effects committed, including destination GPR and ESP, before
         * an address-model change or SS shadow leaves this chain. */
        cmpi(e,A_R0,2); { uint32_t go=arm_branch_slot(e);
            refund(e,left-1u); exit_at(e,in->ip+in->len,XLAT_EXIT_STOP);
            patch(e,go,e->pos,C_NE); }
        return true;
    case PM32_SYS_QUERY: case PM32_SYS_LOAD: {
        const pm32_operand_t *source=op==PM32_SYS_QUERY?&in->b:&in->a;
        if(source->kind==PM32_MEM) {
            effective(e,in); add_segment(e,in->ea.seg); guard(e,2,false,in->ip,left);
        }
        getop(e,source,A_R2); system_call(e,in,left,ctl,0);
        if(op==PM32_SYS_LOAD&&in->sub==PM32_SYS_CR_WRITE) {
            /* A mode-changing CR0 write is committed only after cache_end
             * and the trampoline have released all live code. */
            cmpi(e,A_R0,3); uint32_t go=arm_branch_slot(e);
            refund(e,left-1u); exit_at(e,in->ip+in->len,PM32_EXIT_CR0);
            patch(e,go,e->pos,C_NE);
        }
        if(op==PM32_SYS_QUERY&&in->a.kind==PM32_REG) {
            load(e,A_R1,XOFF(eflags)); imm(e,DP_AND,0,A_R1,A_R1,0x40u);
            cmpi(e,A_R1,0); uint32_t skip=arm_branch_slot(e);
            load(e,A_R1,POFF(io_value)); putop(e,&in->a,A_R1);
            patch(e,skip,e->pos,C_EQ);
        }
        return true;
    }
    case PM32_SYS_READ: {
        const bool mem=in->a.kind==PM32_MEM;
        if(mem) { effective(e,in); add_segment(e,in->ea.seg); guard(e,2,true,in->ip,left); }
        arm_mov32(e,A_R2,0); system_call(e,in,left,ctl,mem?0x4008u:0u);
        load(e,A_R1,POFF(io_value)); putop(e,&in->a,A_R1); return true;
    }
    case PM32_SYS_TABLE:
        effective(e,in); add_segment(e,in->ea.seg);
        guard(e,6,in->sub<PM32_SYS_LGDT,in->ip,left);
        arm_mov(e,A_R2,A_R0); system_call(e,in,left,ctl,0); return true;
    case PM32_SYS_CLTS:
        arm_mov32(e,A_R2,0); system_call(e,in,left,ctl,0); return true;
    default: return false;
    }
}

static unsigned emit_insn(compiler_t *c,const pm32_node_t *node,unsigned left,unsigned prev,bool dead)
{
    arm_emit_t *e=&c->e; const pm32_insn_t *in=&node->insn;
    if(in->op>=PM32_SEG_LOAD&&in->op<=PM32_SYS_CLTS&&system_insn(e,in,left)) return 0;
    if(in->op==PM32_FAR||in->op==PM32_TRAP) {
        unsigned ctl=in->sub|(in->width==16?PM32_SYS_OP16:0u);
        if(in->a.kind==PM32_MEM) {
            effective(e,in); add_segment(e,in->ea.seg); arm_mov(e,A_R2,A_R0);
            ctl|=PM32_SYS_INDIRECT;
        } else {
            getop(e,&in->a,A_R2);
            if(in->op==PM32_FAR&&in->sub!=PM32_SYS_FAR_RET) ctl|=in->b.imm<<16;
        }
        load(e,A_R12,POFF(system)); cmpi(e,A_R12,0); uint32_t missing=arm_branch_slot(e);
        /* Keep the decoded operands for the synchronized slow path. The
         * callback still receives its original ctl ABI, without length. */
        store(e,A_R2,POFF(io_value));
        arm_mov32(e,A_R1,ctl|((uint32_t)in->len<<PM32_TRANSFER_LEN_SHIFT));
        store(e,A_R1,POFF(transfer_ctl));
        arm_mov32(e,A_R1,in->ip+in->len); store(e,A_R1,XOFF(ip));
        arm_mov32(e,A_R1,ctl); arm_mov(e,A_R0,A_R11); arm_blx(e,A_R12);
        cmpi(e,A_R0,0); uint32_t fast=arm_branch_slot(e);
        refund(e,left-1u); exit_at(e,in->ip,PM32_EXIT_TRANSFER);
        patch(e,fast,e->pos,C_NE);
        load(e,A_R1,XOFF(ip)); dynamic_edge(e,A_R1);
        patch(e,missing,e->pos,C_EQ);
        refund(e,left); exit_at(e,in->ip,XLAT_EXIT_SIDE);
        return 0;
    }
    bool ma=in->a.kind==PM32_MEM, mb=in->b.kind==PM32_MEM;
    if((ma||mb)&&vga_scalar(in->op)) {
        const bool write=ma&&!(in->op==PM32_ALU&&(in->sub==7||in->sub==8));
        const unsigned bytes=(ma?in->a.width:in->b.width)/8u;
        effective(e,in); add_segment(e,in->ea.seg);
        const uint32_t done=guard_ex(e,bytes,write,in->ip,left,in);
        (void)scalar_body(e,in,dead);
        join(e,done);
        return 0; /* VGA callback may clobber ARM NZCV; lazy state is live. */
    }
    if((ma||mb)&&(in->op==PM32_MOV||in->op==PM32_MOVZX||in->op==PM32_MOVSX||in->op==PM32_SEG_READ)) {
        effective(e,in); add_segment(e,in->ea.seg);
        memory_move(e,in,left); return 0;
    }
    if(ma&&(in->op==PM32_PUSH||in->op==PM32_CALL_IND||in->op==PM32_JMP_IND||in->op==PM32_MULDIV)) {
        /* Both RAM and VGA paths deliver the operand in R3. In the bus
         * arm PUSH/CALL have already preflighted the stack destination. */
        effective(e,in); add_segment(e,in->ea.seg);
        const uint32_t done=guard_ex(e,in->a.width/8u,false,in->ip,left,in);
        getop(e,&in->a,A_R3);
        join(e,done);
    } else if((ma||mb)&&in->op!=PM32_LEA&&in->op!=PM32_POP&&in->op!=PM32_BIT&&in->op!=PM32_XLAT&&in->op!=PM32_FPU&&in->op!=PM32_BOUND) {
        bool write=ma&&(in->op==PM32_MOV||in->op==PM32_INCDEC||in->op==PM32_NOT||in->op==PM32_NEG||
            in->op==PM32_SHIFT||in->op==PM32_SHLD||in->op==PM32_SHRD||in->op==PM32_SETCC||in->op==PM32_XCHG||
            in->op==PM32_SEG_READ||in->op==PM32_ARPL||
            (in->op==PM32_ALU&&in->sub!=7&&in->sub!=8));
        const unsigned bytes=(ma?in->a.width:in->b.width)/8u;
        effective(e,in); add_segment(e,in->ea.seg);
        guard(e,bytes,write,in->ip,left);
    }
    switch(in->op) {
    case PM32_IO: case PM32_IF: {
        const bool port=in->op==PM32_IO, output=port&&in->sub;
        if(port) {
            getop(e,&in->a,A_R1);
            arm_mov32(e,A_R3,((uint32_t)(in->width/8u)<<16)|(output?PM32_IO_OUT:0u));
            dp(e,DP_ORR,0,A_R1,A_R1,A_R3);
            if(output) getreg(e,0,in->width,A_R2); else arm_mov32(e,A_R2,0);
        } else {
            arm_mov32(e,A_R1,in->sub?PM32_IO_STI:PM32_IO_CLI);
            arm_mov32(e,A_R2,0);
        }
        load(e,A_R12,POFF(io)); cmpi(e,A_R12,0); uint32_t missing=arm_branch_slot(e);
        arm_mov(e,A_R0,A_R11); arm_blx(e,A_R12);
        cmpi(e,A_R0,0); uint32_t ok=arm_branch_slot(e);
        patch(e,missing,e->pos,C_EQ);
        refund(e,left); exit_at(e,in->ip,XLAT_EXIT_SIDE);
        patch(e,ok,e->pos,C_NE);
        if(port&&!output) { load(e,A_R1,POFF(io_value)); putreg(e,0,in->width,A_R1); }
        cmpi(e,A_R0,2); uint32_t done=arm_branch_slot(e);
        /* Completed I/O, IRQ pending, or STI shadow: do not execute
         * the remainder of this basic block. */
        refund(e,left-1u); exit_at(e,in->ip+in->len,XLAT_EXIT_STOP);
        patch(e,done,e->pos,C_NE);
        break;
    }
    case PM32_FPU: {
        const bool wait=in->sub==PM32_FPU_WAIT;
        const bool status_ax=!wait&&!ma&&in->sub==(7u|(4u<<3))&&in->a.reg==0u;
        uint32_t ctl=wait?PM32_FPU_CTL_WAIT:in->sub;
        if(!wait&&in->width==16u) ctl|=PM32_FPU_CTL_OP16;
        if(ma) {
            bool write;
            const unsigned bytes=pm32_fpu_mem_bytes(in->sub,in->width,&write);
            if(!bytes) { e->full=true; break; }
            effective(e,in); add_segment(e,in->ea.seg);
            const uint32_t done=guard_ex(e,bytes,write,in->ip,left,in);
            join(e,done);
            arm_mov(e,A_R2,A_R0); /* checked linear address */
            ctl|=PM32_FPU_CTL_MEM;
        } else {
            arm_mov32(e,A_R2,0);
            if(!wait) ctl|=(uint32_t)in->a.reg<<6;
        }
        load(e,A_R12,POFF(fpu));
        cmpi(e,A_R12,0); const uint32_t missing=arm_branch_slot(e);
        /* FNSTSW AX is the only fpu.c form that touches a GPR. Publish
         * just EAX, preserving its high half; no full register spill. */
        if(status_ax) {
            load(e,A_R3,XOFF(gpr)); arm_ls_imm(e,LS_STR,A_R4,A_R3,0);
        }
        arm_mov32(e,A_R1,ctl); arm_mov(e,A_R0,A_R11); arm_blx(e,A_R12);
        cmpi(e,A_R0,0); const uint32_t ok=arm_branch_slot(e);
        patch(e,missing,e->pos,C_EQ);
        refund(e,left); exit_at(e,in->ip,XLAT_EXIT_SIDE);
        patch(e,ok,e->pos,C_NE);
        if(status_ax) {
            load(e,A_R12,XOFF(gpr)); arm_ls_imm(e,LS_LDR,A_R4,A_R12,0);
        }
        break;
    }
    case PM32_SEG_READ:
        arm_ls_imm(e,LS_LDRH,A_R1,A_R11,POFF(segment_selectors)+2u*in->sub);
        putop(e,&in->a,A_R1); break;
    case PM32_SEG_PUSH:
        arm_ls_imm(e,LS_LDRH,A_R3,A_R11,POFF(segment_selectors)+2u*in->sub);
        stack_write(e,in->width,in->ip,left); break;
    case PM32_ARPL: return scalar_body(e,in,dead);
    case PM32_MOV:
        if(in->a.kind==PM32_REG && in->b.kind==PM32_REG &&
           in->a.width==32u && in->b.width==32u && in->a.reg!=4u && in->b.reg!=4u) {
            if(in->a.reg!=in->b.reg) arm_mov(e,hostreg(in->a.reg),hostreg(in->b.reg));
            break;
        }
        /* fall through */
    case PM32_MOVZX: case PM32_MOVSX:
        getop(e,&in->b,A_R1); if(in->op==PM32_MOVSX) arm_sbfx(e,A_R1,A_R1,0,in->b.width);
        putop(e,&in->a,A_R1); break;
    case PM32_LEA: effective(e,in); putop(e,&in->a,A_R0); break;
    case PM32_XCHG: return scalar_body(e,in,dead);
    case PM32_BIT: {
        const uint32_t ctl=in->a.width|((uint32_t)in->sub<<8);
        if(ma) {
            effective(e,in); arm_mov(e,A_R1,A_R0); getop(e,&in->b,A_R2);
            arm_mov32(e,A_R3,ctl|(in->b.kind==PM32_REG?0x400u:0u)|(in->addr_width==16?0x800u:0u)|
                      ((uint32_t)in->ea.seg<<12));
            call_helper(e,(uintptr_t)&pm32_bit_mem,false);
            cmpi(e,A_R1,0); uint32_t ok=arm_branch_slot(e);
            refund(e,left); exit_at(e,in->ip,XLAT_EXIT_SIDE);
            patch(e,ok,e->pos,C_NE);
        } else {
            getop(e,&in->a,A_R1); getop(e,&in->b,A_R2); arm_mov32(e,A_R3,ctl);
            call_helper(e,(uintptr_t)&pm32_bit_value,false);
            if(in->sub) putop(e,&in->a,A_R1);
        }
        break;
    }
    case PM32_SCAN: return scalar_body(e,in,dead);
    case PM32_XLAT:
        getreg(e,3,32,A_R0); getreg(e,0,8,A_R1); dp(e,DP_ADD,0,A_R0,A_R0,A_R1);
        if(in->addr_width==16) arm_uxth(e,A_R0,A_R0);
        add_segment(e,in->ea.seg);
        memory_move(e,in,left); break;
    case PM32_BOUND: {
        const unsigned w=in->a.width;
        effective(e,in); add_segment(e,in->ea.seg);
        const uint32_t done=guard_ex(e,w/4u,false,in->ip,left,in);
        arm_ls_imm(e,memop(false,w),A_R1,A_LR,0);
        arm_ls_imm(e,memop(false,w),A_R2,A_LR,w/8u);
        getop(e,&in->a,A_R3);
        if(w==16) { arm_sbfx(e,A_R1,A_R1,0,16); arm_sbfx(e,A_R2,A_R2,0,16); arm_sbfx(e,A_R3,A_R3,0,16); }
        cmp(e,A_R3,A_R1); uint32_t below=arm_branch_slot(e);
        cmp(e,A_R3,A_R2); uint32_t above=arm_branch_slot(e);
        uint32_t ok=arm_branch_slot(e);
        patch(e,below,e->pos,C_LT); patch(e,above,e->pos,C_GT);
        refund(e,left-1u); exit_at(e,in->ip,PM32_EXIT_BR);
        patch(e,ok,e->pos,C_AL);
        join(e,done);
        break;
    }
    case PM32_SALC:
        arm_ls_imm(e,LS_LDRB,A_R1,A_R11,XOFF(lazy_cf));
        arm_mov32(e,A_R2,0); dp(e,DP_SUB,0,A_R1,A_R2,A_R1);
        putreg(e,0,8,A_R1); break;
    case PM32_ADJUST:
        if(in->sub==0xd4u&&!in->a.imm) {
            /* AAM 0: same precise fault boundary as DIV/IDIV. */
            refund(e,left-1u); exit_at(e,in->ip,PM32_EXIT_DE); return 0;
        }
        getreg(e,0,16,A_R1); arm_mov32(e,A_R2,in->sub); arm_mov32(e,A_R3,in->a.imm);
        call_helper(e,(uintptr_t)&pm32_adjust_value,false); putreg(e,0,16,A_R1); break;
    case PM32_ALU: case PM32_INCDEC: case PM32_NEG: case PM32_NOT:
    case PM32_SHIFT: case PM32_SHLD: case PM32_SHRD: return scalar_body(e,in,dead);
    case PM32_STRING: {
        /* One AAPCS call for the whole string, not one XRIP entry per
         * element, normally through the region's shared sequence. Inline:
         * marshal only the registers the helper may use. */
        const uint32_t ctl=in->sub|((uint32_t)(in->width/8u)<<8)|
            (in->addr_width==16?0x1000u:0u)|((uint32_t)in->rep<<16)|
            ((uint32_t)(in->segment==PM32_NO_REG?PM32_DS:in->segment)<<24);
        arm_mov32(e,A_R1,ctl);
        if(shared_call(e,SH_STRING)) { hword_ip(e,in->ip); break; }
        load(e,A_R12,XOFF(gpr));
        arm_ls_imm(e,LS_STR,A_R4,A_R12,0);
        arm_ls_imm(e,LS_STR,A_R5,A_R12,4);
        if(in->sub<0x70u) arm_ls_imm(e,LS_STR,A_R6,A_R12,8); /* DX for port strings */
        arm_ls_imm(e,LS_STR,A_R9,A_R12,24);
        arm_ls_imm(e,LS_STR,A_R10,A_R12,28);
        arm_mov(e,A_R0,A_R11);
        arm_mov32(e,A_R12,(uint32_t)(uintptr_t)&pm32_string_exec);
        arm_blx(e,A_R12);
        load(e,A_R12,XOFF(gpr));
        arm_ls_imm(e,LS_LDR,A_R4,A_R12,0);
        arm_ls_imm(e,LS_LDR,A_R5,A_R12,4);
        arm_ls_imm(e,LS_LDR,A_R9,A_R12,24);
        arm_ls_imm(e,LS_LDR,A_R10,A_R12,28);
        cmpi(e,A_R0,0); uint32_t done=arm_branch_slot(e);
        store(e,A_R0,XOFF(exit_kind));
        arm_mov32(e,A_R1,in->ip); store(e,A_R1,XOFF(ip));
        tail(e,POFF(leave));
        patch(e,done,e->pos,C_EQ);
        break;
    }
    case PM32_MULDIV: {
        /* Read the original source, including AH/AX/EAX or DX/EDX aliases,
         * before the helper modifies the implicit accumulator pair. */
        if(ma) arm_mov(e,A_R1,A_R3); else getop(e,&in->a,A_R1);
        load(e,A_R12,XOFF(gpr));
        arm_ls_imm(e,LS_STR,A_R4,A_R12,0);
        arm_ls_imm(e,LS_STR,A_R6,A_R12,8);
        arm_mov32(e,A_R2,in->a.width|((uint32_t)in->sub<<8));
        call_helper(e,(uintptr_t)&pm32_muldiv_exec,false);
        cmpi(e,A_R1,0); uint32_t ok=arm_branch_slot(e);
        /* No architectural change on #DE. Charge the faulting instruction
         * as XRIP does, and deliver the vector without reading it again. */
        refund(e,left-1u); exit_at(e,in->ip,PM32_EXIT_DE);
        patch(e,ok,e->pos,C_NE);
        load(e,A_R12,XOFF(gpr));
        arm_ls_imm(e,LS_LDR,A_R4,A_R12,0);
        arm_ls_imm(e,LS_LDR,A_R6,A_R12,8);
        break;
    }
    case PM32_IMUL: return scalar_body(e,in,dead);
    case PM32_PUSH: if(!ma) getop(e,&in->a,A_R3); stack_write(e,in->width,in->ip,left); break;
    case PM32_STACK: {
        /* No full XRIP handoff. The native helper consumes the checked
         * group and returns in the same AAPCS frame. ESP stays in x.sp. */
        load(e,A_R12,XOFF(gpr));
        for(unsigned r=0;r<8;r++) if(r!=4)
            arm_ls_imm(e,LS_STR,hostreg(r),A_R12,r*4u);
        arm_mov32(e,A_R1,in->sub|((uint32_t)(in->width/8u)<<8)|(in->b.imm<<16));
        arm_mov32(e,A_R2,in->a.imm);
        call_helper(e,(uintptr_t)&pm32_stack_exec,false);
        cmpi(e,A_R1,0); uint32_t ok=arm_branch_slot(e);
        refund(e,left); exit_at(e,in->ip,XLAT_EXIT_SIDE);
        patch(e,ok,e->pos,C_NE);
        load(e,A_R12,XOFF(gpr));
        for(unsigned r=0;r<8;r++) if(r!=4)
            arm_ls_imm(e,LS_LDR,hostreg(r),A_R12,r*4u);
        break;
    }
    case PM32_POP: case PM32_LEAVE:
        if(ma) { pop_memory(e,in,left); break; }
        stack_read(e,in->width,in->ip,left,in->op==PM32_LEAVE);
        if(in->op==PM32_LEAVE) putreg(e,5,in->width,A_R3); else putop(e,&in->a,A_R3);
        break;
    case PM32_CALL: case PM32_CALL_IND:
        /* Indirect target must survive the checked stack write. Store it in
         * scratch ip (not observable on a refusal: exit_at restores EIP). */
        if(in->op==PM32_CALL_IND) { if(!ma) getop(e,&in->a,A_R3); store(e,A_R3,XOFF(ip)); }
        arm_mov32(e,A_R3,in->ip+in->len);
        stack_push(e,in->width,in->ip,left);
        /* fall_edge lays an unplaced local target immediately after CALL.
         * Its head decides whether ESP needs to be committed. */
        c->pending_sp=in->op==PM32_CALL && node->taken!=PM32_NO_EDGE &&
                      !c->ws->emitted[node->taken] && c->ws->preds[node->taken]==1 && PM32_LIGHT_HEADS;
        if(!c->pending_sp) store(e,A_R0,XOFF(sp));
        if(in->op==PM32_CALL_IND) { load(e,A_R1,XOFF(ip)); dynamic_edge(e,A_R1); }
        else fall_edge(c,node->taken,in->target);
        break;
    case PM32_RET:
        stack_read(e,in->width,in->ip,left,false);
        if(in->a.imm) { load(e,A_R0,XOFF(sp)); arm_addw(e,A_R0,A_R0,in->a.imm); store(e,A_R0,XOFF(sp)); }
        /* The leaf is an exported entry and may have other callers.
         * Always pop the real EIP. A mismatch uses normal dispatch. */
        if(node->taken!=PM32_NO_EDGE) {
            arm_mov32(e,A_R0,in->target); cmp(e,A_R3,A_R0);
            edge_cc(c,node->taken,C_EQ);
        }
        dynamic_edge(e,A_R3); break;
    case PM32_JMP_IND: if(!ma) getop(e,&in->a,A_R3); dynamic_edge(e,A_R3); break;
    case PM32_JMP: fall_edge(c,node->taken,in->target); break;
    case PM32_JCC: case PM32_LOOP: {
        int cc=-1; uint32_t skip=NO_LABEL;
        if(in->op==PM32_JCC) {
            cc=fused(in->sub,prev);
            if(cc<0) { condition(e,in->sub); cmpi(e,A_R0,0); cc=C_NE; }
        } else {
            getreg(e,1,in->addr_width,A_R1);
            if(in->sub!=3) { arm_subw(e,A_R1,A_R1,1); if(in->addr_width==16) arm_uxth(e,A_R1,A_R1); putreg(e,1,in->addr_width,A_R1); }
            cmpi(e,A_R1,0); cc=in->sub==3?C_EQ:C_NE;
            if(in->sub<2) { skip=arm_branch_slot(e); condition(e,in->sub==0?5u:4u); cmpi(e,A_R0,0); cc=C_NE; }
        }
        if(node->taken!=PM32_NO_EDGE) edge_cc(c,node->taken,cc);
        else {
            uint32_t not_taken=arm_branch_slot(e);
            edge(c,node->taken,in->target);
            patch(e,not_taken,e->pos,cc^1);
        }
        if(skip!=NO_LABEL) patch(e,skip,e->pos,C_EQ);
        fall_edge(c,node->fall,in->ip+in->len); break;
    }
    case PM32_SETCC: return scalar_body(e,in,dead);
    case PM32_CBW: getreg(e,0,in->width==32?16u:8u,A_R1); arm_sbfx(e,A_R1,A_R1,0,in->width==32?16:8); putreg(e,0,in->width,A_R1); break;
    case PM32_CWD: getreg(e,0,in->width,A_R1); arm_sbfx(e,A_R1,A_R1,in->width-1u,1); putreg(e,2,in->width,A_R1); break;
    case PM32_FLAGS: {
        if(in->sub==0x9d) {
            const unsigned bytes=in->width/8u;
            load(e,A_R0,XOFF(sp)); add_segment(e,PM32_SS); guard(e,bytes,false,in->ip,left);
            arm_ls_imm(e,memop(false,in->width),A_R1,A_LR,0);
            call_helper(e,(uintptr_t)&pm32_popf_value,false);
            cmpi(e,A_R1,0); uint32_t ok=arm_branch_slot(e);
            refund(e,left); exit_at(e,in->ip,XLAT_EXIT_SIDE);
            patch(e,ok,e->pos,C_NE);
            load(e,A_R0,XOFF(sp)); arm_addw(e,A_R0,A_R0,bytes); store(e,A_R0,XOFF(sp));
        } else {
            arm_mov32(e,A_R1,in->sub);
            if(in->sub==0x9e) getreg(e,4,8,A_R2); else arm_mov32(e,A_R2,0);
            call_helper(e,(uintptr_t)&pm32_flags_value,false);
            if(in->sub==0x9c) { arm_mov(e,A_R3,A_R1); stack_write(e,in->width,in->ip,left); }
            else if(in->sub==0x9f) putreg(e,4,8,A_R1);
        }
        break;
    }
    case PM32_CLD: case PM32_STD:
        load(e,A_R1,XOFF(eflags)); imm(e,in->op==PM32_CLD?DP_BIC:DP_ORR,0,A_R1,A_R1,0x400u); store(e,A_R1,XOFF(eflags)); break;
    case PM32_NOP: break;
    default: e->full=true; break;
    }
    return 0; /* conservatively discard ARM NZCV provenance */
}

/* No flag-elision across an operation that can side-exit, a helper,
 * a control edge, a budget/IRQ check or a flag consumer. A following
 * register-only full ALU makes the preceding arithmetic flags dead. */
static bool flags_dead(const pm32_graph_t *g,const uint16_t *block,unsigned next,unsigned n)
{
    const pm32_insn_t *p=&g->nodes[block[0]].insn;
    if(p->op!=PM32_ALU&&p->op!=PM32_INCDEC&&p->op!=PM32_NEG) return false;
    /* INC/DEC after INC/DEC: CF passes through both unchanged, so the
     * later one rebuilds the same flags from the state before the first. */
    const bool incdec=p->op==PM32_INCDEC;
    for(unsigned j=next;j<n;j++) {
        p=&g->nodes[block[j]].insn;
        if(p->op!=PM32_LEA&&(p->a.kind==PM32_MEM||p->b.kind==PM32_MEM)) return false;
        if(p->op==PM32_NEG) return true;
        if(p->op==PM32_ALU) return p->sub!=2&&p->sub!=3;
        if(p->op==PM32_INCDEC) return incdec;
        switch(p->op) {
        case PM32_MOV: case PM32_MOVZX: case PM32_MOVSX: case PM32_LEA:
        case PM32_XCHG: case PM32_NOT: case PM32_NOP: case PM32_CBW: case PM32_CWD: break;
        default: return false;
        }
    }
    return false;
}

/* An internal Jcc edge to a light head only debits the budget. Its
 * first instruction must replace every arithmetic flag before it can
 * fault, consume carry or return to the dispatcher. */
static bool overwrites_flags(const pm32_graph_t *g,const pm32_native_workspace_t *ws,uint16_t i)
{
    if(i==PM32_NO_EDGE||!light_candidate(g,ws,i)) return false;
    const pm32_insn_t *in=&g->nodes[i].insn;
    if(in->a.kind!=PM32_REG||in->b.kind==PM32_MEM||!supported(in)) return false;
    return in->op==PM32_NEG||(in->op==PM32_ALU&&in->sub!=2&&in->sub!=3);
}

/* CMP / TEST followed by a direct condition can keep the flags in ARM
 * NZCV alone when neither successor can observe the x86 flags. */
static unsigned branch_compare(compiler_t *c,const pm32_graph_t *g,const uint16_t *block)
{
    const pm32_insn_t *in=&g->nodes[block[0]].insn;
    if(in->op!=PM32_ALU||(in->sub!=7&&in->sub!=8)||in->a.kind!=PM32_REG||
       in->a.width!=32||in->a.reg==4||in->b.kind==PM32_MEM) return 0;
    const pm32_node_t *j=&g->nodes[block[1]];
    const unsigned kind=in->sub==7?FK_SUB:FK_LOGIC;
    if(j->insn.op!=PM32_JCC||fused(j->insn.sub,kind)<0||
       !overwrites_flags(g,c->ws,j->taken)||!overwrites_flags(g,c->ws,j->fall)) return 0;
    const int op=in->sub==7?DP_SUB:DP_AND, ra=hostreg(in->a.reg);
    if(in->b.kind==PM32_IMM) {
        if(!arm_dp_imm(&c->e,op,1,A_PC,ra,in->b.imm)) return 0;
    } else if(in->b.kind==PM32_REG&&in->b.reg!=4)
        dp(&c->e,op,1,A_PC,ra,hostreg(in->b.reg));
    else return 0;
    return kind;
}

/* A direct read-modify-write leaves the stored value in R1. Only reuse
 * it for an immediate reload of the exact same operand in this block.
 * The store changes no address register. MOV may itself replace one. */
static bool same_reload(const pm32_insn_t *a,const pm32_insn_t *m)
{
    return m->op==PM32_MOV&&m->a.kind==PM32_REG&&m->b.kind==PM32_MEM&&
           m->b.width==a->a.width&&m->addr_width==a->addr_width&&
           m->ea.seg==a->ea.seg&&m->ea.base==a->ea.base&&m->ea.index==a->ea.index&&
           m->ea.scale==a->ea.scale&&m->ea.disp==a->ea.disp;
}

/* A memory ALU can have a preceding rotate, a following reload or both.
 * Check RAM before changing guest state. A rotate must not change the
 * address or supply carry to the ALU. */
static unsigned alu_group(arm_emit_t *e,const pm32_graph_t *g,const uint16_t *block,unsigned left)
{
    if(left<2) return 0;
    /* A register ALU just before ROL/ROR normally has to produce flags
     * because the rotate preserves SF/ZF/PF/AF. The next full ALU kills
     * them on success. On a failed guard replay both before the access. */
    const pm32_insn_t *before=&g->nodes[block[0]].insn;
    const bool prefix=left>=3&&before->op==PM32_ALU&&before->sub<7&&
        before->a.kind==PM32_REG&&before->a.width==32&&before->a.reg!=4&&
        before->b.kind!=PM32_MEM&&g->nodes[block[1]].insn.op==PM32_SHIFT;
    const uint16_t prefix_node=prefix?block[0]:PM32_NO_EDGE;
    if(prefix) { ++block; --left; }
    const pm32_insn_t *first=&g->nodes[block[0]].insn;
    const bool rotate=first->op==PM32_SHIFT;
    if(rotate&&(first->sub>1||first->a.kind!=PM32_REG||first->a.width!=32||
       first->a.reg==4||first->b.kind!=PM32_IMM||!(first->b.imm&31u))) return 0;
    const pm32_insn_t *a=&g->nodes[block[rotate]].insn;
    if(a->op!=PM32_ALU||(rotate&&(a->sub==2||a->sub==3))) return 0;
    const bool ma=a->a.kind==PM32_MEM;
    const bool write=ma&&a->sub!=7&&a->sub!=8;
    const unsigned next=rotate+1u;
    const bool reload=write&&left>next&&same_reload(a,&g->nodes[block[next]].insn);
    if(!rotate&&!reload) return 0;
    pm32_native_cold_t *s=NULL;
    if(ma||a->b.kind==PM32_MEM) {
        if(rotate&&(a->ea.base==first->a.reg||a->ea.index==first->a.reg)) return 0;
        if(prefix&&(a->ea.base==before->a.reg||a->ea.index==before->a.reg)) return 0;
        s=cold_stub(e,reload?COLD_RELOAD:COLD_ROTATE);
        if(!s) return 0;
        effective(e,a); add_segment(e,a->ea.seg);
        guard_hot_t h;
        guard_checks(e,a->a.width/8u,write,&h,false);
        if(h.n>PM32_COLD_SLOTS) { e->full=true; return 0; }
        s->prefix=prefix_node;
        s->move=rotate?first:NULL; s->resume=block[rotate]; s->remaining=(uint8_t)(left-rotate);
        s->n=(uint8_t)h.n;
        for(unsigned k=0;k<h.n;k++) { s->slot[k]=(uint16_t)h.bad[k]; s->cc[k]=(uint8_t)h.cc[k]; }
    }
    if(prefix) alu(e,before,true);
    if(rotate) {
        const unsigned n=first->b.imm&31u;
        const int reg=hostreg(first->a.reg);
        arm_shift_imm(e,SH_ROR,reg,reg,first->sub?n:32u-n);
    }
    if(!s) return 1u+prefix; /* Keep ordinary flag elision and Jcc fusion on the ALU. */
    /* A forwarded MOV cannot fault. Only the direct path may look past it
     * for a flag overwrite. The fallback always emits the full ALU flags. */
    scalar_body(e,a,reload&&flags_dead(g,block+rotate,2,left-rotate));
    if(reload) putop(e,&g->nodes[block[next]].insn.a,A_R1);
    s->ret=(uint16_t)e->pos;
    return prefix+next+reload;
}

/* A register leaf has no memory operations, helpers or intermediate
 * exits. If it cannot observe ESP, CALL and RET cancel the SP adjustment.
 * The checked return-address write still happened. Preserve post-push
 * R0 across the budget check for an exit before the first leaf instruction. */
static bool leaf_budget(compiler_t *c,const pm32_graph_t *g,unsigned n)
{
#if XLAT_PM32_POLL_AB
    if(pm32_ab_mode==PM32_AB_OLD_SP) return false;
#endif
    for(unsigned j=0;j+1<n;j++) {
        const pm32_operand_t *b=&g->nodes[c->ws->block[j]].insn.b;
        if(b->kind==PM32_REG&&b->reg==4u) return false;
    }
    arm_emit_t *e=&c->e;
    pm32_native_cold_t *s=cold_stub(e,COLD_CALL_BUDGET);
    if(!s) return false;
    s->ip=g->nodes[c->ws->block[0]].insn.ip; s->n=1;
    load(e,A_R1,XOFF(budget)); imm(e,DP_SUB,1,A_R1,A_R1,n);
    s->slot[0]=(uint16_t)arm_branch_slot(e); s->cc[0]=C_LT;
    store(e,A_R1,XOFF(budget));
    return true;
}

bool pm32_emit_region(uint8_t *buf,uint32_t cap,const pm32_graph_t *g,
                      pm32_native_workspace_t *ws,pm32_native_region_t *out)
{
    return pm32_emit_region_mode(buf,cap,g,ws,out,false);
}

bool pm32_emit_region_mode(uint8_t *buf,uint32_t cap,const pm32_graph_t *g,
                           pm32_native_workspace_t *ws,pm32_native_region_t *out,
                           bool segmented)
{
    if(!out) return false;
    out->count=0; out->size=0;
    if(!buf||((uintptr_t)buf&3u)||!g||!ws||!g->count||g->count>PM32_REGION_INSNS||!supported(&g->nodes[0].insn)) return false;
    compiler_t c={.e={.buf=buf,.cap=cap},.ws=ws,.segmented=segmented,.pending=PM32_NO_EDGE};
    for(unsigned i=0;i<g->count;i++) {
        ws->label[i]=NO_LABEL; ws->preds[i]=ws->leader[i]=ws->emitted[i]=0;
    }
    ws->leader[0]=1;
    for(unsigned i=0;i<g->count;i++) {
        const pm32_node_t *p=&g->nodes[i];
        if(!p->insn.len||p->insn.len>15) return false;
        /* REP charges a variable number of steps. Isolate strings so
         * their helper owns exactly one block debit and no later op. */
        if(!supported(&p->insn)||p->insn.op==PM32_STRING) ws->leader[i]=1;
        if(p->fall!=PM32_NO_EDGE) {
            if(p->fall>=g->count||g->nodes[p->fall].insn.ip!=p->insn.ip+p->insn.len) return false;
            ws->preds[p->fall]++;
            if(is_control(p->insn.op)||!supported(&p->insn)||p->insn.op==PM32_STRING) ws->leader[p->fall]=1;
        }
        if(p->taken!=PM32_NO_EDGE) {
            if(p->taken>=g->count||g->nodes[p->taken].insn.ip!=p->insn.target) return false;
            ws->preds[p->taken]++; ws->leader[p->taken]=1;
        }
    }
    for(unsigned i=0;i<g->count;i++) if(ws->preds[i]!=1) ws->leader[i]=1;
    unsigned count=0,nlight=0;
    /* Graph discovery order is not execution order (a branch enqueues both
     * successors). Follow actual fall edges to form long straight-line
     * blocks, not neighboring array indices. Emit the root first. */
    for(unsigned pass=0;pass<2&&!c.e.full;pass++) for(unsigned root=0;root<g->count&&!c.e.full;root++) {
        if(ws->emitted[root]||(!pass&&!ws->leader[root])) continue;
        /* Then the deferred successor of each block while it is free. */
        for(unsigned i=root;!c.e.full;) {
        flush_fall(&c,(uint16_t)i);
        const pm32_node_t *p=&g->nodes[i]; ws->label[i]=c.e.pos;
        if(!supported(&p->insn)) { exit_at(&c.e,p->insn.ip,XLAT_EXIT_SIDE); ws->emitted[i]=1; break; }
        unsigned n=0, j=i;
        do {
            ws->block[n++]=(uint16_t)j; ws->emitted[j]=1;
            p=&g->nodes[j];
            if(is_control(p->insn.op)||p->fall==PM32_NO_EDGE) break;
            j=p->fall;
        } while(n<PM32_BLOCK_INSNS&&!ws->leader[j]&&!ws->emitted[j]&&supported(&g->nodes[j].insn));
        const head_kind_t head=block_head(g,ws,i,n);
        const bool paired=c.pending_sp&&head==HEAD_REGISTER_LEAF&&leaf_budget(&c,g,n);
        if(c.pending_sp&&!paired) {
            store(&c.e,A_R0,XOFF(sp));
            ws->label[i]=c.e.pos; /* only the fall-through CALL owes the store */
        }
        c.pending_sp=false;
        if(head==HEAD_REGISTER_LEAF) {
            /* Outside callers and resumed calls always use the ordinary
             * checked entry and pop the actual return address below. */
            if(!paired) begin_block(&c.e,g->nodes[i].insn.ip,n,true);
            for(unsigned k=0;k+1<n;k++)
                emit_insn(&c,&g->nodes[ws->block[k]],n-k,0,flags_dead(g,ws->block+k,1,n-k));
            if(!paired) {
                load(&c.e,A_R0,XOFF(sp)); arm_addw(&c.e,A_R0,A_R0,4); store(&c.e,A_R0,XOFF(sp));
            }
            edge_cc(&c,g->nodes[ws->block[n-1]].taken,C_AL);
        } else if(head!=HEAD_FULL) ws->light_entry[nlight++]=(uint8_t)count;
        out->entries[count++]=(pm32_native_entry_t){g->nodes[i].insn.ip,c.e.pos};
        if(head==HEAD_LIGHT) light_block(&c.e,n);
#if XLAT_PM32_POLL_AB
        else if(head==HEAD_RETURN_IRQ) return_irq_block(&c.e,g->nodes[i].insn.ip,n);
#endif
        else begin_block(&c.e,g->nodes[i].insn.ip,n,head==HEAD_LEAF);
        unsigned prev=0;
        for(j=0;j<n&&!c.e.full;) {
            unsigned k=stack_group(&c.e,g,ws->block,j,n);
            if(!k) k=alu_group(&c.e,g,ws->block+j,n-j);
            if(k) { j+=k; prev=0; }
            else {
                if(n-j==2) {
                    const unsigned kind=branch_compare(&c,g,ws->block+j);
                    if(kind) { prev=kind; ++j; continue; }
                }
                prev=emit_insn(&c,&g->nodes[ws->block[j]],n-j,prev,flags_dead(g,ws->block+j,1,n-j));
                ++j;
            }
        }
        p=&g->nodes[ws->block[n-1]];
        if(!is_control(p->insn.op)) {
            if(p->fall!=PM32_NO_EDGE) ws->leader[p->fall]=1;
            fall_edge(&c,p->fall,p->insn.ip+p->insn.len);
        }
        if(c.pending==PM32_NO_EDGE||ws->emitted[c.pending]) break;
        i=c.pending;
        }
    }
    if(c.pending_sp) return false; /* no unconsumed CALL store on publication */
    flush_fall(&c,PM32_NO_EDGE);
    emit_cold(&c,g);
    for(unsigned k=0;k<nlight&&!c.e.full;k++) {
        pm32_native_entry_t *en=&out->entries[ws->light_entry[k]];
        const uint32_t stub=c.e.pos;
        entry_stub(&c,en->eip,en->offset);
        en->offset=stub;
    }
    emit_shared(&c);
    for(unsigned i=0;i<c.nf&&!c.e.full;i++) {
        const pm32_native_fix_t *f=&ws->fixes[i];
        patch(&c.e,f->site,ws->label[f->node],f->cc);
    }
    if(c.e.full) return false;
    out->size=c.e.pos; out->count=count; return true;
}
