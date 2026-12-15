#include "pm32_decode.h"

typedef struct { const uint8_t *p; unsigned n, pos; bool bad; } reader_t;
static uint32_t readn(reader_t *r, unsigned n)
{
    uint32_t v = 0;
    if (n > r->n - r->pos) { r->bad = true; return 0; }
    for (unsigned i = 0; i < n; ++i) v |= (uint32_t)r->p[r->pos++] << (8u*i);
    return v;
}
static uint32_t sign8(uint32_t x) { return (x ^ 0x80u) - 0x80u; }
static uint32_t sign16(uint32_t x) { return (x ^ 0x8000u) - 0x8000u; }
/* Only forms implemented by fpu_exec1/2 without cpu_setexc may run in
 * native code. Use the full architectural memory extent for environment
 * images even though the current FPU only accesses some of their fields. */
unsigned pm32_fpu_mem_bytes(unsigned sub,unsigned width,bool *write)
{
    static const uint8_t size[8][8]={
        {4,4,4,4,4,4,4,4},     /* D8: m32real */
        {4,0,4,4,28,2,28,2},   /* D9: real, environment, control */
        {4,4,4,4,4,4,4,4},     /* DA: m32int */
        {4,4,4,4,0,10,0,10},   /* DB: m32int, m80real */
        {8,8,8,8,8,8,8,8},     /* DC: m64real */
        {8,8,8,8,108,0,108,2}, /* DD: real, int64, state, status */
        {2,2,2,2,2,2,2,2},     /* DE: m16int */
        {2,2,2,2,10,8,10,8},   /* DF: int16/64, BCD */
    };
    *write=false;
    if(sub>=64u) return 0;
    const unsigned op=sub&7u,group=sub>>3;
    unsigned bytes=size[op][group];
    if(!bytes) return 0;
    if(width==16u && (group==4u||group==6u)) {
        if(op==1u) bytes=14;
        if(op==5u) bytes=94;
    }
    *write=(op==1u&&(group==2u||group==3u||group==6u||group==7u)) ||
           (op==3u&&(group==1u||group==2u||group==3u||group==7u)) ||
           (op==5u&&(group==1u||group==2u||group==3u||group==6u||group==7u)) ||
           (op==7u&&(group==1u||group==2u||group==3u||group==6u||group==7u));
    return bytes;
}
static bool fpu_reg_ok(unsigned op,unsigned group,unsigned rm)
{
    switch(op) {
    case 0: case 4: case 6: return true;
    case 1:
        /* fpu_exec1 treats all D9 /2 register encodings as FNOP. */
        if(group==4u) return rm==0u||rm==1u||rm==4u||rm==5u;
        if(group==5u) return rm!=7u;
        return true;
    case 2: return group<=3u||(group==5u&&rm==1u);
    case 3: return group<=3u||(group==4u&&rm<=5u)||group==5u||group==6u;
    case 5: return group<=5u;
    case 7: return group<=3u||(group==4u&&rm==0u)||group==5u||group==6u;
    default: return false;
    }
}

static pm32_operand_t regop(unsigned r, unsigned w)
{ return (pm32_operand_t){.kind=PM32_REG,.reg=(uint8_t)r,.width=(uint8_t)w}; }
static pm32_operand_t immop(uint32_t v, unsigned w)
{ return (pm32_operand_t){.imm=v,.kind=PM32_IMM,.width=(uint8_t)w}; }
static pm32_operand_t memop(unsigned w)
{ return (pm32_operand_t){.kind=PM32_MEM,.width=(uint8_t)w}; }
static pm32_operand_t rmop(reader_t *r, pm32_insn_t *in, unsigned m, unsigned w)
{
    const unsigned mod=m>>6, rm=m&7u;
    if (mod==3) return regop(rm,w);
    pm32_ea_t *e=&in->ea;
    e->seg=PM32_DS;
    if (in->addr_width==32) {
        unsigned base=rm;
        if (rm==4) {
            const unsigned sib=readn(r,1);
            base=sib&7u;
            e->scale=(uint8_t)(sib>>6);
            if (((sib>>3)&7u)!=4u) e->index=(uint8_t)((sib>>3)&7u);
        }
        if (!mod && base==5) e->disp=readn(r,4);
        else {
            e->base=(uint8_t)base;
            if (base==4 || base==5) e->seg=PM32_SS;
        }
        if (mod==1) e->disp=sign8(readn(r,1));
        if (mod==2) e->disp=readn(r,4);
    } else {
        static const uint8_t bases[8]={3,3,5,5,6,7,5,3};
        static const uint8_t indices[8]={6,7,6,7,PM32_NO_REG,PM32_NO_REG,PM32_NO_REG,PM32_NO_REG};
        if (!mod && rm==6) e->disp=readn(r,2);
        else {
            e->base=bases[rm]; e->index=indices[rm];
            if (e->base==5) e->seg=PM32_SS;
        }
        if (mod==1) e->disp=sign8(readn(r,1));
        if (mod==2) e->disp=readn(r,2);
    }
    if (in->segment!=PM32_NO_REG) e->seg=in->segment;
    return memop(w);
}
static void rel(reader_t *r, pm32_insn_t *in, unsigned n)
{
    uint32_t d=readn(r,n);
    if(n==1) d=sign8(d);
    else if(n==2) d=sign16(d);
    in->target=in->ip+r->pos+d;
    if(in->width==16) in->target&=0xffffu;
}
static bool decode(reader_t *r, pm32_insn_t *in)
{
    unsigned o;
    for (;;) {
        o=readn(r,1);
        if (r->bad) return false;
        unsigned group=0, s=PM32_NO_REG;
        switch(o) {
        case 0x66: group=1; in->width=16; break;
        case 0x67: group=2; in->addr_width=16; break;
        case 0xf2: case 0xf3:
            if(in->rep==0xf0u) return false;
            group=4; in->rep=(uint8_t)o; break;
        case 0x26: s=PM32_ES; break; case 0x2e: s=PM32_CS; break;
        case 0x36: s=PM32_SS; break; case 0x3e: s=PM32_DS; break;
        case 0x64: s=PM32_FS; break; case 0x65: s=PM32_GS; break;
        case 0xf0:
            if(in->rep&&in->rep!=0xf0u) return false;
            group=4; in->rep=0xf0; break; /* validate after decoding */
        default: break;
        }
        if (s!=PM32_NO_REG) { group=8; in->segment=(uint8_t)s; }
        if (!group) break;
        /* XRIP: size overrides are idempotent; last segment/REP wins.
         * readn() still enforces the architectural 15-byte bound. */
    }
    const unsigned w=in->width, n=w/8u;
    unsigned m, sub, z;
    pm32_operand_t a,b;
    if (o<0x40 && (o&7u)<6u) { /* ADD..CMP, all six basic encodings */
        z=(o&1u)?w:8u;
        in->op=PM32_ALU; in->sub=(uint8_t)(o>>3);
        if ((o&7u)>=4u) { in->a=regop(0,z); in->b=immop(readn(r,z/8u),z); }
        else {
            m=readn(r,1); a=rmop(r,in,m,z); b=regop((m>>3)&7u,z);
            in->a=(o&2u)?b:a; in->b=(o&2u)?a:b;
        }
        return true;
    }
    if(o>=0x40 && o<=0x4f) { in->op=PM32_INCDEC; in->sub=(uint8_t)((o>>3)&1u); in->a=regop(o&7u,w); return true; }
    if(o>=0x50 && o<=0x5f) { in->op=o<0x58?PM32_PUSH:PM32_POP; in->a=regop(o&7u,w); return true; }
    if(o>=0x70 && o<=0x7f) { in->op=PM32_JCC; in->sub=(uint8_t)(o&15u); rel(r,in,1); return true; }
    if(o>=0xb0 && o<=0xbf) { z=o<0xb8?8u:w; in->op=PM32_MOV; in->a=regop(o&7u,z); in->b=immop(readn(r,z/8u),z); return true; }
    if(o>=0x90 && o<=0x97) { in->op=o==0x90?PM32_NOP:PM32_XCHG; if(o!=0x90){in->a=regop(0,w);in->b=regop(o&7u,w);} return true; }
    switch(o) {
    case 0x06: case 0x0e: case 0x16: case 0x1e:
        in->op=PM32_SEG_PUSH; in->sub=(uint8_t)(o>>3); return true;
    case 0x07: case 0x17: case 0x1f:
        in->op=PM32_SEG_POP; in->sub=(uint8_t)(o>>3); return true;
    case 0x27: case 0x2f: case 0x37: case 0x3f:
        in->op=PM32_ADJUST; in->sub=(uint8_t)o; return true;
    case 0x60: case 0x61:
        in->op=PM32_STACK; in->sub=(uint8_t)o; return true;
    case 0x62:
        m=readn(r,1); in->op=PM32_BOUND;
        in->a=regop((m>>3)&7u,w); in->b=rmop(r,in,m,w);
        return in->b.kind==PM32_MEM;
    case 0x63:
        m=readn(r,1); in->op=PM32_ARPL;
        in->a=rmop(r,in,m,16); in->b=regop((m>>3)&7u,16); return true;
    case 0x68: case 0x6a:
        in->op=PM32_PUSH; in->a=immop(o==0x68?readn(r,n):sign8(readn(r,1)),w); return true;
    case 0x69: case 0x6b:
        m=readn(r,1); in->op=PM32_IMUL; in->a=regop((m>>3)&7u,w); in->b=rmop(r,in,m,w);
        in->c=immop(o==0x69?readn(r,n):sign8(readn(r,1)),w); return true;
    case 0x6c: case 0x6d: case 0x6e: case 0x6f:
        in->op=PM32_STRING; in->sub=(uint8_t)o; in->width=(o&1u)?(uint8_t)w:8; return true;
    case 0x80: case 0x81: case 0x82: case 0x83:
        z=(o==0x80||o==0x82)?8u:w; m=readn(r,1); in->op=PM32_ALU; in->sub=(uint8_t)((m>>3)&7u);
        in->a=rmop(r,in,m,z); in->b=immop(o==0x83?sign8(readn(r,1)):readn(r,z/8u),z); return true;
    case 0x84: case 0x85: case 0x86: case 0x87: case 0x88: case 0x89: case 0x8a: case 0x8b:
        z=(o&1u)?w:8u; m=readn(r,1); a=rmop(r,in,m,z); b=regop((m>>3)&7u,z);
        in->op=o<0x86?PM32_ALU:o<0x88?PM32_XCHG:PM32_MOV;
        in->sub=o<0x86?8:0;
        in->a=o>=0x8a?b:a; in->b=o>=0x8a?a:b; return true;
    case 0x8c:
        m=readn(r,1); sub=(m>>3)&7u; if(sub>PM32_GS) return false;
        in->op=PM32_SEG_READ; in->sub=(uint8_t)sub;
        in->a=rmop(r,in,m,(m>>6)==3?w:16u); return true;
    case 0x8d:
        m=readn(r,1); in->op=PM32_LEA; in->a=regop((m>>3)&7u,w); in->b=rmop(r,in,m,w); return in->b.kind==PM32_MEM;
    case 0x8e:
        m=readn(r,1); sub=(m>>3)&7u; if(sub>PM32_GS||sub==PM32_CS) return false;
        in->op=PM32_SEG_LOAD; in->sub=(uint8_t)sub; in->a=rmop(r,in,m,16); return true;
    case 0x8f:
        m=readn(r,1); if(m&0x38u) return false;
        in->op=PM32_POP; in->a=rmop(r,in,m,w); return true;
    case 0x98: in->op=PM32_CBW; return true;
    case 0x99: in->op=PM32_CWD; return true;
    case 0x9a: case 0xea:
        in->op=PM32_FAR; in->sub=o==0x9a?PM32_SYS_FAR_CALL:PM32_SYS_FAR_JMP;
        in->a=immop(readn(r,n),w); in->b=immop(readn(r,2),16); return true;
    case 0x9b: in->op=PM32_FPU; in->sub=PM32_FPU_WAIT; return true;
    case 0x9c: case 0x9d: case 0x9e: case 0x9f:
        in->op=PM32_FLAGS; in->sub=(uint8_t)o; return true;
    case 0xa0: case 0xa1: case 0xa2: case 0xa3:
        z=(o&1u)?w:8u; in->op=PM32_MOV;
        in->ea.disp=readn(r,in->addr_width/8u); in->ea.seg=in->segment==PM32_NO_REG?PM32_DS:in->segment;
        a=regop(0,z); b=memop(z); in->a=o&2u?b:a; in->b=o&2u?a:b; return true;
    case 0xa4: case 0xa5: case 0xa6: case 0xa7: case 0xaa: case 0xab: case 0xac: case 0xad: case 0xae: case 0xaf:
        in->op=PM32_STRING; in->sub=(uint8_t)o; in->width=(o&1u)?(uint8_t)w:8; return true;
    case 0xa8: case 0xa9:
        z=(o&1u)?w:8u; in->op=PM32_ALU; in->sub=8; in->a=regop(0,z); in->b=immop(readn(r,z/8u),z); return true;
    case 0xc0: case 0xc1: case 0xd0: case 0xd1: case 0xd2: case 0xd3:
        z=(o&1u)?w:8u; m=readn(r,1); sub=(m>>3)&7u;
        if(sub==6u) sub=4u; /* XRIP accepts /6 as SHL */
        in->op=PM32_SHIFT; in->sub=(uint8_t)sub; in->a=rmop(r,in,m,z);
        in->b=o<0xd0?immop(readn(r,1),8):o<0xd2?immop(1,8):regop(1,8); return true;
    case 0xc2: case 0xc3:
        in->op=PM32_RET; in->a=immop(o==0xc2?readn(r,2):0,16); return true;
    case 0xc4: case 0xc5:
        m=readn(r,1); in->op=PM32_SEG_PTR; in->sub=o==0xc4?PM32_ES:PM32_DS;
        in->a=regop((m>>3)&7u,w); in->b=rmop(r,in,m,w); return in->b.kind==PM32_MEM;
    case 0xc6: case 0xc7:
        z=(o&1u)?w:8u; m=readn(r,1); if(m&0x38u) return false;
        in->op=PM32_MOV; in->a=rmop(r,in,m,z); in->b=immop(readn(r,z/8u),z); return true;
    case 0xc8:
        in->op=PM32_STACK; in->sub=(uint8_t)o;
        in->a=immop(readn(r,2),16); in->b=immop(readn(r,1)&31u,8); return true;
    case 0xc9: in->op=PM32_LEAVE; return true;
    case 0xca: case 0xcb:
        in->op=PM32_FAR; in->sub=PM32_SYS_FAR_RET;
        in->a=immop(o==0xca?readn(r,2):0,16); return true;
    case 0xcc: case 0xcd: case 0xce: case 0xcf:
        in->op=PM32_TRAP;
        in->sub=o==0xce?PM32_SYS_INTO:o==0xcf?PM32_SYS_IRET:PM32_SYS_INT;
        in->a=immop(o==0xcd?readn(r,1):o==0xcc?3u:o==0xce?4u:0u,8); return true;
    case 0xd4: case 0xd5:
        in->op=PM32_ADJUST; in->sub=(uint8_t)o; in->a=immop(readn(r,1),8); return true;
#ifndef XRIP_NO_SALC
    case 0xd6: in->op=PM32_SALC; return true;
#endif
    case 0xd7:
        in->op=PM32_XLAT; in->a=regop(0,8); in->b=memop(8);
        in->ea.base=3; in->ea.seg=in->segment==PM32_NO_REG?PM32_DS:in->segment; return true;
    case 0xd8: case 0xd9: case 0xda: case 0xdb:
    case 0xdc: case 0xdd: case 0xde: case 0xdf: {
        m=readn(r,1); sub=(o-0xd8u)|(((m>>3)&7u)<<3);
        if((m>>6)==3u) {
            if(!fpu_reg_ok(o-0xd8u,(m>>3)&7u,m&7u)) return false;
        } else {
            bool write;
            if(!pm32_fpu_mem_bytes(sub,w,&write)) return false;
        }
        in->op=PM32_FPU; in->sub=(uint8_t)sub;
        in->a=rmop(r,in,m,w); return true;
    }
    case 0xe0: case 0xe1: case 0xe2: case 0xe3:
        in->op=PM32_LOOP; in->sub=(uint8_t)(o&3u); rel(r,in,1); return true;
    case 0xe4: case 0xe5: case 0xe6: case 0xe7:
    case 0xec: case 0xed: case 0xee: case 0xef:
        in->op=PM32_IO; in->sub=(uint8_t)((o&2u)!=0); /* OUT */
        in->width=(o&1u)?(uint8_t)w:8;
        in->a=o<0xe8?immop(readn(r,1),16):regop(2,16); return true;
    case 0xe8: case 0xe9: case 0xeb:
        in->op=o==0xe8?PM32_CALL:PM32_JMP; rel(r,in,o==0xeb?1u:n); return true;
    case 0xf4:
        in->op=PM32_TRAP; in->sub=PM32_SYS_HLT; in->a=immop(0,8); return true;
    case 0xf5: case 0xf8: case 0xf9:
        in->op=PM32_FLAGS; in->sub=(uint8_t)o; return true;
    case 0xf6: case 0xf7:
        z=(o&1u)?w:8u; m=readn(r,1); sub=(m>>3)&7u;
        in->a=rmop(r,in,m,z); in->sub=(uint8_t)sub;
        if(sub<2){in->op=PM32_ALU;in->sub=8;in->b=immop(readn(r,z/8u),z);}
        else in->op=sub==2?PM32_NOT:sub==3?PM32_NEG:PM32_MULDIV;
        return true;
    case 0xfa: case 0xfb:
        in->op=PM32_IF; in->sub=(uint8_t)(o&1u); return true;
    case 0xfc: case 0xfd: in->op=o==0xfc?PM32_CLD:PM32_STD; return true;
    case 0xfe: case 0xff:
        z=o==0xfe?8u:w; m=readn(r,1); sub=(m>>3)&7u;
        if(sub<2) {in->op=PM32_INCDEC;in->sub=(uint8_t)sub;}
        else if(o==0xff && (sub==2||sub==4||sub==6)) in->op=sub==2?PM32_CALL_IND:sub==4?PM32_JMP_IND:PM32_PUSH;
        else if(o==0xff && (sub==3||sub==5) && (m>>6)!=3) {
            in->op=PM32_FAR; in->sub=sub==3?PM32_SYS_FAR_CALL:PM32_SYS_FAR_JMP;
        } else return false;
        in->a=rmop(r,in,m,z); return true;
    case 0x0f:
        o=readn(r,1);
        if(o>=0x80 && o<=0x8f){in->op=PM32_JCC;in->sub=(uint8_t)(o&15u);rel(r,in,n);return true;}
        /* SETcc ignores the ModR/M reg field, as op_0f_386 does. */
        if(o>=0x90 && o<=0x9f){m=readn(r,1);in->op=PM32_SETCC;in->sub=(uint8_t)(o&15u);in->a=rmop(r,in,m,8);return true;}
        if(o==0xa0 || o==0xa8){in->op=PM32_SEG_PUSH;in->sub=o==0xa0?PM32_FS:PM32_GS;return true;}
        if(o==0xa1 || o==0xa9){in->op=PM32_SEG_POP;in->sub=o==0xa1?PM32_FS:PM32_GS;return true;}
        if(o==0xb2 || o==0xb4 || o==0xb5){
            m=readn(r,1); in->op=PM32_SEG_PTR; in->sub=o==0xb2?PM32_SS:o==0xb4?PM32_FS:PM32_GS;
            in->a=regop((m>>3)&7u,w); in->b=rmop(r,in,m,w); return in->b.kind==PM32_MEM;
        }
        if(o==0x02 || o==0x03){
            m=readn(r,1); in->op=PM32_SYS_QUERY; in->sub=o==2?PM32_SYS_LAR:PM32_SYS_LSL;
            in->a=regop((m>>3)&7u,w); in->b=rmop(r,in,m,16); return true;
        }
        if(o==0x00){
            m=readn(r,1); sub=(m>>3)&7u; if(sub>5u) return false;
            a=rmop(r,in,m,16);
            if(sub<2u){in->op=PM32_SYS_READ;in->sub=PM32_SYS_SLDT+sub;in->a=a;}
            else if(sub<4u){in->op=PM32_SYS_LOAD;in->sub=PM32_SYS_LLDT+sub-2u;in->a=a;}
            else {in->op=PM32_SYS_QUERY;in->sub=PM32_SYS_VERR+sub-4u;in->b=a;}
            return true;
        }
        if(o==0x01){
            m=readn(r,1); sub=(m>>3)&7u;
            if(sub<4u){in->op=PM32_SYS_TABLE;in->sub=PM32_SYS_SGDT+sub;in->a=rmop(r,in,m,16);return in->a.kind==PM32_MEM;}
            if(sub==4u){in->op=PM32_SYS_READ;in->sub=PM32_SYS_SMSW;in->a=rmop(r,in,m,(m>>6)==3?w:16u);return true;}
            if(sub==6u){in->op=PM32_SYS_LOAD;in->sub=PM32_SYS_LMSW;in->a=rmop(r,in,m,16);return true;}
            return false;
        }
        if(o==0x06){in->op=PM32_SYS_CLTS;in->sub=PM32_SYS_CLEAR_TS;return true;}
        if(o>=0x20&&o<=0x23){
            m=readn(r,1); sub=(m>>3)&7u;
            if((m>>6)!=3u||(!(o&1u)&&sub!=0u&&sub!=2u&&sub!=3u)) return false;
            in->op=o&2u?PM32_SYS_LOAD:PM32_SYS_READ;
            in->sub=(uint8_t)((o&1u?PM32_SYS_DR_READ:PM32_SYS_CR_READ)+((o&2u)!=0));
            in->a=regop(m&7u,32); in->b=immop(sub,8); return true;
        }
        if(o==0xa3 || o==0xab || o==0xb3 || o==0xbb || o==0xba){
            m=readn(r,1); sub=(m>>3)&7u;
            if(o==0xba && sub<4u) return false;
            in->op=PM32_BIT; in->sub=(uint8_t)(o==0xba?sub-4u:(o>>3)&3u);
            in->a=rmop(r,in,m,w);
            in->b=o==0xba?immop(readn(r,1),8):regop(sub,w); return true;
        }
        if(o==0xbc || o==0xbd){
            m=readn(r,1); in->op=PM32_SCAN; in->sub=(uint8_t)(o&1u);
            in->a=regop((m>>3)&7u,w); in->b=rmop(r,in,m,w); return true;
        }
        if(o==0xa4 || o==0xa5 || o==0xac || o==0xad){
            m=readn(r,1);in->op=o<0xac?PM32_SHLD:PM32_SHRD;in->a=rmop(r,in,m,w);in->b=regop((m>>3)&7u,w);
            in->c=(o&1u)?regop(1,8):immop(readn(r,1),8);return true;
        }
        if(o==0xaf){m=readn(r,1);in->op=PM32_IMUL;in->a=regop((m>>3)&7u,w);in->b=rmop(r,in,m,w);return true;}
        if(o==0xb6 || o==0xb7 || o==0xbe || o==0xbf){
            z=(o&1u)?16u:8u; m=readn(r,1);
            /* XRIP accepts the word-to-word aliases as ordinary MOV. */
            in->op=z==w?PM32_MOV:o<0xbe?PM32_MOVZX:PM32_MOVSX;
            in->a=regop((m>>3)&7u,w);in->b=rmop(r,in,m,z);return true;
        }
        return false;
    default: return false; /* unsupported/system transfers */
    }
}
/* XRIP executes one guest instruction atomically with respect to guest
 * IRQs, and has no other guest CPU. Admit the documented memory RMW LOCK
 * forms; keep unsupported/invalid uses on XRIP's existing path. */
static bool lockable(const pm32_insn_t *in)
{
    if(in->a.kind!=PM32_MEM) return false;
    switch(in->op) {
    case PM32_ALU: return in->sub<7u;
    case PM32_BIT: return in->sub!=0u;
    case PM32_XCHG: case PM32_INCDEC: case PM32_NEG: case PM32_NOT: return true;
    default: return false;
    }
}
bool pm32_decode(const uint8_t *bytes, size_t available, uint32_t eip, pm32_insn_t *out)
{
    if(!bytes || !out || !available)return false;
    reader_t r={bytes,(unsigned)(available>15u?15u:available),0,false};
    pm32_insn_t in={0};
    in.ip=eip;in.width=in.addr_width=32;in.segment=PM32_NO_REG;
    in.ea.base=in.ea.index=PM32_NO_REG;in.ea.seg=PM32_DS;
    if(!decode(&r,&in)||r.bad||!r.pos)return false;
    if(in.rep==0xf0u) {
        if(!lockable(&in)) return false;
        in.rep=0; /* existing RMW emitter; no interrupt inside an instruction */
    } else if(in.op!=PM32_STRING) {
        /* XRIP ignores REP/REPNE on non-string instructions (F3 90 too). */
        in.rep=0;
    }
    in.len=(uint8_t)r.pos;
    *out=in;return true;
}

typedef struct {
    pm32_discover_stop_fn stop; void *context;
    pm32_discover_fill_fn fill; void *fill_context;
} discover_stop_t;
static uint16_t discover_one(const uint8_t *bytes,size_t size,uint32_t base,uint32_t ip,pm32_graph_t *g,
                             const discover_stop_t *stop)
{
    const uint32_t off=ip-base;
    if(ip<base || (size_t)off>=size)return PM32_NO_EDGE;
    /* One scan: a known start, an address inside a known instruction, and
     * the nearest known start above ip (overlap with the new instruction). */
    uint32_t next=UINT32_MAX;
    for(unsigned i=0;i<g->count;i++){
        const uint32_t d=ip-g->start[i];
        if(!d)return (uint16_t)i;
        if(d<g->len[i])return PM32_NO_EDGE;
        const uint32_t up=g->start[i]-ip;
        if(up<next)next=up;
    }
    if(g->count==PM32_REGION_INSNS)return PM32_NO_EDGE;
    if(g->count && stop->stop && stop->stop(stop->context,ip))return PM32_NO_EDGE;
    size_t n=size-off;
    if(n>15u)n=15u;
    if(stop->fill)stop->fill(stop->fill_context,off,(uint32_t)n);
    pm32_insn_t in;
    if(!pm32_decode(bytes+off,n,ip,&in))return PM32_NO_EDGE;
    if((uint64_t)ip+in.len>UINT64_C(0x100000000))return PM32_NO_EDGE;
    if(next<in.len)return PM32_NO_EDGE;
    const uint16_t i=g->count++;
    g->nodes[i]=(pm32_node_t){.insn=in,.fall=PM32_NO_EDGE,.taken=PM32_NO_EDGE};
    g->start[i]=ip; g->len[i]=in.len;
    return i;
}
static bool discover(const uint8_t *bytes,size_t available,uint32_t base,uint32_t entry,pm32_graph_t *g,
                     const discover_stop_t *stop);
bool pm32_discover_until(const uint8_t *bytes,size_t available,uint32_t base,uint32_t entry,pm32_graph_t *g,
                         pm32_discover_stop_fn stop_fn,void *context)
{
    const discover_stop_t stop={stop_fn,context,NULL,NULL};
    return discover(bytes,available,base,entry,g,&stop);
}
/* Only extend straight-line integer code. In particular, do not enter a
 * second function or follow arbitrary branches from the continuation. */
static bool leaf_op(unsigned op)
{
    switch(op) {
    case PM32_MOV:case PM32_MOVZX:case PM32_MOVSX:case PM32_LEA:
    case PM32_ALU:case PM32_INCDEC:case PM32_NOT:case PM32_NEG:case PM32_NOP:
        return true;
    default:return false;
    }
}
#define LEAF_INSNS 8u
#define LEAF_DISTANCE 256u
/* Speculate only in unused graph slots. No existing edge is changed until
 * both the leaf and its return site pass the normal discovery checks. */
static bool local_leaf(const uint8_t *bytes,size_t size,uint32_t base,pm32_graph_t *g,
                       const discover_stop_t *stop,pm32_node_t *call)
{
    const uint16_t first=g->count;
    const uint32_t ret=call->insn.ip+call->insn.len;
    uint32_t ip=call->insn.target;
    if(call->insn.width!=32 || ip==ret ||
       (ip>ret ? ip-ret : ret-ip)>LEAF_DISTANCE) return false;
    for(unsigned n=0;n<LEAF_INSNS;n++) {
        const uint16_t i=discover_one(bytes,size,base,ip,g,stop);
        if(i!=first+n) break; /* external edge, overlap or shared code */
        pm32_node_t *p=&g->nodes[i];
        if(leaf_op(p->insn.op)) {
            p->fall=i+1u;
            ip+=p->insn.len;
            continue;
        }
        if(p->insn.op!=PM32_RET || p->insn.width!=32 || p->insn.a.imm) break;
        const uint16_t back=discover_one(bytes,size,base,ret,g,stop);
        if(back==PM32_NO_EDGE || (back>=first && back<=i)) break;
        call->taken=first;
        call->fall=back;
        p->taken=back;
        p->insn.target=ret; /* prediction only, checked after the pop */
        /* Add at most one short return block. A branch back into the
         * caller stays local. Other targets use ordinary dispatch. */
        if(back<first) return true; /* already part of the caller */
        for(uint16_t j=back;j<g->count;j++) {
            pm32_node_t *q=&g->nodes[j];
            unsigned op=q->insn.op;
            if(op==PM32_JCC || op==PM32_LOOP || op==PM32_JMP) {
                for(uint16_t k=0;k<first;k++)
                    if(g->start[k]==q->insn.target) { q->taken=k; break; }
                break;
            }
            if(!leaf_op(op) || j+1u-back>=LEAF_INSNS) break;
            q->fall=discover_one(bytes,size,base,q->insn.ip+q->insn.len,g,stop);
            if(q->fall!=j+1u) break;
        }
        return true;
    }
    g->count=first;
    return false;
}
bool pm32_discover_fill(const uint8_t *bytes,size_t available,uint32_t base,uint32_t entry,pm32_graph_t *g,
                        pm32_discover_stop_fn stop_fn,void *context,
                        pm32_discover_fill_fn fill,void *fill_context)
{
    const discover_stop_t stop={stop_fn,context,fill,fill_context};
    if(!discover(bytes,available,base,entry,g,&stop)) return false;
    for(unsigned i=0;i<g->count;i++) {
        pm32_node_t *p=&g->nodes[i];
        if(p->insn.op==PM32_CALL && local_leaf(bytes,available,base,g,&stop,p)) break;
    }
    return true;
}
static bool discover(const uint8_t *bytes,size_t available,uint32_t base,uint32_t entry,pm32_graph_t *g,
                     const discover_stop_t *stop)
{
    if(!g)return false;
    g->count=0;
    if(!bytes || (uint64_t)available>UINT64_C(0x100000000)-base)return false;
    if(discover_one(bytes,available,base,entry,g,stop)==PM32_NO_EDGE)return false;
    for(unsigned i=0;i<g->count;i++){
        pm32_node_t *p=&g->nodes[i];const pm32_insn_t *in=&p->insn;
        switch(in->op){
        case PM32_CALL:case PM32_CALL_IND:case PM32_JMP_IND:case PM32_RET:case PM32_FAR:case PM32_TRAP:break;
        case PM32_JMP:p->taken=discover_one(bytes,available,base,in->target,g,stop);break;
        case PM32_JCC:case PM32_LOOP:
            p->taken=discover_one(bytes,available,base,in->target,g,stop);
            /* fall through */
        default:p->fall=discover_one(bytes,available,base,in->ip+in->len,g,stop);break;
        }
    }
    return true;
}
bool pm32_discover(const uint8_t *bytes,size_t available,uint32_t base,uint32_t entry,pm32_graph_t *g)
{
    return pm32_discover_until(bytes,available,base,entry,g,NULL,NULL);
}
