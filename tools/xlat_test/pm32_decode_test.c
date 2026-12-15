#include "pm32_decode.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint32_t seed=0x937a5721u;
static uint32_t rng(void){seed^=seed<<13;seed^=seed>>17;seed^=seed<<5;return seed;}
static unsigned cases;
static pm32_insn_t check(const uint8_t *p,unsigned n,uint32_t ip,unsigned op)
{
    pm32_insn_t in;
    assert(pm32_decode(p,n,ip,&in));
    assert(in.len==n && in.op==op && in.ip==ip);
    for(unsigned k=0;k<n;k++){
        pm32_insn_t out;memset(&out,0xa5,sizeof out);
        pm32_insn_t old;memcpy(&old,&out,sizeof old);
        assert(!pm32_decode(p,k,ip,&out));
        assert(!memcmp(&old,&out,sizeof out));
    }
    cases++;
    return in;
}
static void check_ea(void)
{
    /* Full ModR/M + SIB enumeration, both address sizes and all 3
     * operand widths. Use a deliberately negative displacement. */
    for(unsigned addr=16;addr<=32;addr+=16)for(unsigned w=8;w<=32;w*=2)
    for(unsigned m=0;m<256;m++){
        unsigned mod=m>>6,rm=m&7u;
        unsigned ns=addr==32 && mod!=3 && rm==4?256:1;
        for(unsigned sib=0;sib<ns;sib++){
            uint8_t p[15];unsigned n=0;
            if(addr==16)p[n++]=0x67;
            if(w==16)p[n++]=0x66;
            p[n++]=w==8?0x8a:0x8b;p[n++]=(uint8_t)m;
            if(ns==256)p[n++]=(uint8_t)sib;
            unsigned base=PM32_NO_REG,index=PM32_NO_REG,scale=0,seg=PM32_DS,nd=0;
            if(mod!=3){
                if(addr==32){
                    unsigned x=rm==4?(sib&7):rm;
                    if(mod || x!=5){base=x;if(x==4||x==5)seg=PM32_SS;}
                    else nd=4;
                    if(rm==4){scale=sib>>6;unsigned y=(sib>>3)&7;if(y!=4)index=y;}
                    if(mod==1)nd=1;else if(mod==2)nd=4;
                }else{
                    if(!mod&&rm==6)nd=2;
                    else if(rm<4){base=rm<2?3:5;index=rm&1?7:6;}
                    else base=rm==4?6:rm==5?7:rm==6?5:3;
                    if(base==5)seg=PM32_SS;
                    if(mod==1)nd=1;else if(mod==2)nd=2;
                }
            }
            for(unsigned j=0;j<nd;j++)p[n++]=(uint8_t)(0x80+j);
            pm32_insn_t in=check(p,n,0x12345678,PM32_MOV);
            assert(in.addr_width==addr && in.a.kind==PM32_REG && in.a.reg==((m>>3)&7) && in.a.width==w && in.b.width==w);
            if(mod==3)assert(in.b.kind==PM32_REG && in.b.reg==rm);
            else{
                uint32_t disp=nd==0?0:nd==1?0xffffff80u:nd==2?0x8180u:0x83828180u;
                assert(in.b.kind==PM32_MEM && in.ea.base==base && in.ea.index==index && in.ea.scale==scale && in.ea.seg==seg && in.ea.disp==disp);
            }
        }
    }
}
#define CHECK(op, ...) check((const uint8_t[]){__VA_ARGS__}, sizeof((const uint8_t[]){__VA_ARGS__}), 0x12345678u, op)
static void check_ops(void)
{
    pm32_insn_t in;
    in=CHECK(PM32_MOV,0x8a,0xe5);assert(in.a.reg==4&&in.a.width==8&&in.b.reg==5); /* AH,CH */
    in=CHECK(PM32_MOV,0x64,0x8b,0x44,0x8d,0x80);assert(in.ea.seg==PM32_FS&&in.ea.base==5&&in.ea.index==1&&in.ea.scale==2&&in.ea.disp==0xffffff80u);
    in=CHECK(PM32_MOV,0x67,0x66,0xa1,0x34,0x12);assert(in.b.kind==PM32_MEM&&in.ea.disp==0x1234&&in.b.width==16);
    in=CHECK(PM32_MOV,0xa3,0xef,0xcd,0xab,0x89);assert(in.a.kind==PM32_MEM&&in.ea.disp==0x89abcdefu);
    in=CHECK(PM32_ALU,0x83,0xeb,0xff);assert(in.sub==5&&in.b.imm==UINT32_MAX&&in.a.reg==3);
    in=CHECK(PM32_ALU,0x66,0x81,0x35,0x78,0x56,0x34,0x12,0xef,0xcd);assert(in.sub==6&&in.ea.disp==0x12345678&&in.b.imm==0xcdef);
    in=CHECK(PM32_ALU,0xf6,0xc4,0x80);assert(in.sub==8&&in.a.reg==4&&in.a.width==8);
    in=CHECK(PM32_MOVSX,0x0f,0xbe,0xc7);assert(in.b.reg==7&&in.b.width==8&&in.a.width==32);
    in=CHECK(PM32_MOVZX,0x0f,0xb7,0x05,0x00,0x00,0x20,0x00);assert(in.b.width==16&&in.ea.disp==0x200000);
    in=CHECK(PM32_SHLD,0x0f,0xa4,0xd8,0x1f);assert(in.a.reg==0&&in.b.reg==3&&in.c.imm==31);
    in=CHECK(PM32_SHRD,0x66,0x0f,0xad,0xc8);assert(in.a.width==16&&in.b.reg==1&&in.c.kind==PM32_REG&&in.c.width==8);
    in=CHECK(PM32_IMUL,0x6b,0xd9,0x80);assert(in.a.reg==3&&in.b.reg==1&&in.c.imm==0xffffff80u);
    in=CHECK(PM32_MULDIV,0xf6,0xe4);assert(in.sub==4&&in.a.width==8&&in.a.reg==4);
    in=CHECK(PM32_MULDIV,0x66,0xf7,0x3b);assert(in.sub==7&&in.a.width==16&&in.a.kind==PM32_MEM);
    in=CHECK(PM32_SHIFT,0xd0,0xf0);assert(in.sub==4&&in.a.width==8);
    in=CHECK(PM32_CALL,0xe8,0,0,0x10,0);assert(in.target==0x1244567du);
    in=CHECK(PM32_JCC,0x0f,0x85,0xfa,0xff,0xff,0xff);assert(in.target==in.ip&&in.sub==5);
    in=CHECK(PM32_JMP,0x66,0xe9,0xfc,0xff);assert(in.target==0x5678);
    in=CHECK(PM32_CALL_IND,0xff,0x54,0x24,0x08);assert(in.a.kind==PM32_MEM&&in.ea.base==4&&in.ea.seg==PM32_SS);
    in=CHECK(PM32_RET,0xc2,0x34,0x12);assert(in.a.imm==0x1234&&in.width==32);
    in=CHECK(PM32_POP,0x8f,0x04,0x24);assert(in.a.kind==PM32_MEM&&in.ea.base==4);
    in=CHECK(PM32_LOOP,0x67,0xe2,0xfd);assert(in.addr_width==16&&in.target==in.ip);
    in=CHECK(PM32_STRING,0xf3,0x66,0x67,0xa5);assert(in.rep==0xf3&&in.width==16&&in.addr_width==16&&in.sub==0xa5);
    in=CHECK(PM32_STRING,0xf2,0xae);assert(in.rep==0xf2&&in.width==8);
    in=CHECK(PM32_PUSH,0x6a,0x80);assert(in.a.imm==0xffffff80u&&in.a.width==32);
    in=CHECK(PM32_STACK,0x60);assert(in.sub==0x60&&in.width==32);
    in=CHECK(PM32_STACK,0x66,0x61);assert(in.sub==0x61&&in.width==16);
    in=CHECK(PM32_STACK,0xc8,0x34,0x12,0xff);assert(in.sub==0xc8&&in.a.imm==0x1234&&in.b.imm==31&&in.width==32);
    in=CHECK(PM32_STACK,0x66,0xc8,0,0,0);assert(in.width==16&&in.b.imm==0);
    in=CHECK(PM32_FLAGS,0x9c);assert(in.sub==0x9c&&in.width==32);
    in=CHECK(PM32_FLAGS,0x66,0x9d);assert(in.sub==0x9d&&in.width==16);
    in=CHECK(PM32_FLAGS,0x9e);assert(in.sub==0x9e);
    in=CHECK(PM32_FLAGS,0x9f);assert(in.sub==0x9f);
    in=CHECK(PM32_FLAGS,0xf5);assert(in.sub==0xf5);
    in=CHECK(PM32_FLAGS,0xf8);assert(in.sub==0xf8);
    in=CHECK(PM32_FLAGS,0xf9);assert(in.sub==0xf9);
    in=CHECK(PM32_BIT,0x0f,0xa3,0xcb);assert(!in.sub&&in.a.reg==3&&in.b.reg==1&&in.a.width==32);
    in=CHECK(PM32_BIT,0x66,0x0f,0xbb,0x0b);assert(in.sub==3&&in.a.kind==PM32_MEM&&in.a.width==16&&in.b.reg==1);
    in=CHECK(PM32_BIT,0x0f,0xba,0x33,0xff);assert(in.sub==2&&in.a.kind==PM32_MEM&&in.b.kind==PM32_IMM&&in.b.imm==255);
    in=CHECK(PM32_SCAN,0x66,0x0f,0xbd,0xc3);assert(in.sub==1&&in.a.width==16&&in.a.reg==0&&in.b.reg==3);
    in=CHECK(PM32_XLAT,0x67,0xd7);assert(in.addr_width==16&&in.a.width==8&&in.ea.base==3);
    in=CHECK(PM32_BOUND,0x62,0x03);assert(in.a.reg==0&&in.b.kind==PM32_MEM&&in.b.width==32);
    in=CHECK(PM32_XCHG,0x87,0x1b);assert(in.a.kind==PM32_MEM&&in.b.reg==3);
    in=CHECK(PM32_ADJUST,0x27);assert(in.sub==0x27);
    in=CHECK(PM32_ADJUST,0xd4,10);assert(in.sub==0xd4&&in.a.imm==10);
    in=CHECK(PM32_ADJUST,0xd4,0);assert(in.sub==0xd4&&in.a.imm==0);
    in=CHECK(PM32_ALU,0x82,0xc0,1);assert(in.sub==0&&in.a.width==8&&in.b.imm==1);
    in=CHECK(PM32_ALU,0xf6,0xc8,0xaa);assert(in.sub==8&&in.a.width==8&&in.b.imm==0xaa);
    in=CHECK(PM32_SEG_READ,0x8c,0xe0);assert(in.a.kind==PM32_REG&&in.a.width==32&&in.sub==PM32_FS);
    in=CHECK(PM32_SEG_READ,0x66,0x8c,0xe8);assert(in.a.width==16&&in.sub==PM32_GS);
    in=CHECK(PM32_SEG_READ,0x64,0x8c,0x2b);assert(in.a.kind==PM32_MEM&&in.a.width==16&&in.ea.seg==PM32_FS&&in.sub==PM32_GS);
    in=CHECK(PM32_SEG_PUSH,0x06);assert(in.width==32&&in.sub==PM32_ES);
    in=CHECK(PM32_SEG_PUSH,0x0e);assert(in.sub==PM32_CS);
    in=CHECK(PM32_SEG_PUSH,0x16);assert(in.sub==PM32_SS);
    in=CHECK(PM32_SEG_PUSH,0x1e);assert(in.sub==PM32_DS);
    in=CHECK(PM32_SEG_PUSH,0x0f,0xa0);assert(in.sub==PM32_FS);
    in=CHECK(PM32_SEG_PUSH,0x66,0x0f,0xa8);assert(in.width==16&&in.sub==PM32_GS);
    in=CHECK(PM32_ARPL,0x65,0x63,0x0b);assert(in.a.kind==PM32_MEM&&in.a.width==16&&in.b.width==16&&in.ea.seg==PM32_GS);
    in=CHECK(PM32_STRING,0x64,0xf3,0xa4);assert(in.segment==PM32_FS&&in.rep==0xf3);
    in=CHECK(PM32_SETCC,0x0f,0x95,0xc4);assert(in.a.reg==4&&in.a.width==8&&in.sub==5);
    in=CHECK(PM32_SEG_LOAD,0x8e,0xd8);assert(in.sub==PM32_DS&&in.a.width==16&&in.a.reg==0);
    in=CHECK(PM32_SEG_LOAD,0x65,0x8e,0x23);assert(in.sub==PM32_FS&&in.a.kind==PM32_MEM&&in.ea.seg==PM32_GS);
    in=CHECK(PM32_SEG_POP,0x0f,0xa1);assert(in.sub==PM32_FS&&in.width==32);
    in=CHECK(PM32_SEG_POP,0x66,0x0f,0xa9);assert(in.sub==PM32_GS&&in.width==16);
    in=CHECK(PM32_SEG_POP,0x17);assert(in.sub==PM32_SS);
    in=CHECK(PM32_SEG_PTR,0xc4,0x03);assert(in.sub==PM32_ES&&in.a.width==32&&in.b.kind==PM32_MEM);
    in=CHECK(PM32_SEG_PTR,0x66,0xc5,0x03);assert(in.sub==PM32_DS&&in.a.width==16);
    in=CHECK(PM32_SEG_PTR,0x0f,0xb2,0x23);assert(in.sub==PM32_SS&&in.a.reg==4);
    in=CHECK(PM32_SEG_PTR,0x0f,0xb4,0x03);assert(in.sub==PM32_FS);
    in=CHECK(PM32_SEG_PTR,0x0f,0xb5,0x03);assert(in.sub==PM32_GS);
    in=CHECK(PM32_SYS_QUERY,0x0f,0x02,0xc3);assert(in.sub==PM32_SYS_LAR&&in.b.width==16&&in.a.width==32);
    in=CHECK(PM32_SYS_QUERY,0x66,0x0f,0x03,0x03);assert(in.sub==PM32_SYS_LSL&&in.a.width==16&&in.b.kind==PM32_MEM);
    in=CHECK(PM32_SYS_QUERY,0x0f,0x00,0xe0);assert(in.sub==PM32_SYS_VERR&&in.a.kind==PM32_NONE);
    in=CHECK(PM32_SYS_QUERY,0x0f,0x00,0xe8);assert(in.sub==PM32_SYS_VERW);
    in=CHECK(PM32_SYS_READ,0x0f,0x00,0xc0);assert(in.sub==PM32_SYS_SLDT&&in.a.width==16);
    in=CHECK(PM32_SYS_READ,0x0f,0x00,0x0b);assert(in.sub==PM32_SYS_STR&&in.a.kind==PM32_MEM);
    in=CHECK(PM32_SYS_READ,0x0f,0x01,0xe0);assert(in.sub==PM32_SYS_SMSW&&in.a.width==32);
    in=CHECK(PM32_SYS_LOAD,0x0f,0x00,0xd0);assert(in.sub==PM32_SYS_LLDT);
    in=CHECK(PM32_SYS_LOAD,0x0f,0x00,0xd8);assert(in.sub==PM32_SYS_LTR);
    in=CHECK(PM32_SYS_TABLE,0x0f,0x01,0x03);assert(in.sub==PM32_SYS_SGDT);
    in=CHECK(PM32_SYS_TABLE,0x0f,0x01,0x0b);assert(in.sub==PM32_SYS_SIDT);
    in=CHECK(PM32_SYS_TABLE,0x66,0x0f,0x01,0x13);assert(in.sub==PM32_SYS_LGDT&&in.width==16);
    in=CHECK(PM32_SYS_TABLE,0x0f,0x01,0x1b);assert(in.sub==PM32_SYS_LIDT);
    in=CHECK(PM32_SYS_CLTS,0x0f,0x06);assert(in.sub==PM32_SYS_CLEAR_TS);
    in=CHECK(PM32_SYS_LOAD,0x0f,0x01,0xf0);assert(in.sub==PM32_SYS_LMSW&&in.a.width==16);
    in=CHECK(PM32_SYS_LOAD,0x0f,0x22,0xc0);assert(in.sub==PM32_SYS_CR_WRITE&&in.b.imm==0&&in.a.width==32);
    in=CHECK(PM32_SYS_READ,0x66,0x0f,0x20,0xda);assert(in.sub==PM32_SYS_CR_READ&&in.b.imm==3&&in.a.reg==2&&in.a.width==32);
    in=CHECK(PM32_SYS_LOAD,0x0f,0x23,0xf8);assert(in.sub==PM32_SYS_DR_WRITE&&in.b.imm==7);
    in=CHECK(PM32_ALU,0xf0,0x01,0x00);assert(!in.rep&&in.a.kind==PM32_MEM);
    in=CHECK(PM32_BIT,0xf0,0x0f,0xba,0x38,1);assert(!in.rep&&in.sub==3);
#ifndef XRIP_NO_SALC
    in=CHECK(PM32_SALC,0xd6);
#endif
    in=CHECK(PM32_FAR,0x9a,0x78,0x56,0x34,0x12,0x08,0);assert(in.sub==PM32_SYS_FAR_CALL&&in.a.imm==0x12345678&&in.b.imm==8);
    in=CHECK(PM32_FAR,0x66,0xea,0x34,0x12,0x08,0);assert(in.sub==PM32_SYS_FAR_JMP&&in.a.imm==0x1234&&in.width==16);
    in=CHECK(PM32_FAR,0xff,0x18);assert(in.sub==PM32_SYS_FAR_CALL&&in.a.kind==PM32_MEM);
    in=CHECK(PM32_FAR,0xca,0x34,0x12);assert(in.sub==PM32_SYS_FAR_RET&&in.a.imm==0x1234);
    in=CHECK(PM32_TRAP,0xcc);assert(in.sub==PM32_SYS_INT&&in.a.imm==3);
    in=CHECK(PM32_TRAP,0xcd,0x21);assert(in.sub==PM32_SYS_INT&&in.a.imm==0x21);
    in=CHECK(PM32_TRAP,0xce);assert(in.sub==PM32_SYS_INTO&&in.a.imm==4);
    in=CHECK(PM32_TRAP,0xcf);assert(in.sub==PM32_SYS_IRET&&in.width==32);
    in=CHECK(PM32_TRAP,0x66,0xcf);assert(in.sub==PM32_SYS_IRET&&in.width==16);
    in=CHECK(PM32_TRAP,0xf4);assert(in.sub==PM32_SYS_HLT);
    in=CHECK(PM32_NOP,0xf3,0x90);assert(!in.rep);
    in=CHECK(PM32_NOP,0x66,0x66,0x90);assert(in.width==16);
    in=CHECK(PM32_MOV,0x64,0x65,0x67,0x67,0x8b,0x00);
    assert(in.ea.seg==PM32_GS&&in.addr_width==16);
    in=CHECK(PM32_STRING,0xf2,0xf3,0xa7);assert(in.rep==0xf3);
    in=CHECK(PM32_STRING,0xf3,0xf2,0xa7);assert(in.rep==0xf2);
    in=CHECK(PM32_ALU,0xf0,0xf0,0x01,0x00);assert(!in.rep);
    in=CHECK(PM32_MOV,0x66,0x0f,0xb7,0xc3);assert(in.a.width==16&&in.b.width==16);
    in=CHECK(PM32_MOV,0x66,0x0f,0xbf,0x03);assert(in.b.kind==PM32_MEM);
    in=CHECK(PM32_SETCC,0x0f,0x95,0xfc);assert(in.a.reg==4&&in.sub==5);
    in=CHECK(PM32_FPU,0xd9,0xd7);assert(in.sub==(1u|(2u<<3)));
    const uint8_t forbidden[][8]={{0x8e,0xc8},{0x8e,0xf0},{0x0f,0x22,0xc8},{0x0f,0x20,0x00},{0xf0,0x01,0xc0},{0xf0,0x39,0x00},{0xf0,0xa4},{0xf0,0xf3,0x01,0x00},{0xf3,0xf0,0x01,0x00},{0xff,0xd8},{0x8d,0xc0},{0xc7,0xc8},{0x0f,0x01,0xd0},{0x62,0xc0},{0x0f,0xba,0xc0,1},{0x0f,0xc8},{0x0f,0xc1,0xc0},{0x0f,0xb1,0xc0},{0x8c,0xf0},{0x8c,0xf8},{0x0f,0xb2,0xc0},{0xc4,0xc0},{0x0f,0x00,0xf0}};
    for(unsigned i=0;i<sizeof forbidden/sizeof forbidden[0];i++)assert(!pm32_decode(forbidden[i],8,0x100000,&in));
}
/* Enumerate every ESC + ModR/M encoding with both operand sizes and
 * both address sizes. Independent masks mirror the implemented fpu.c
 * cases, not the translator's admission function. */
static void check_fpu(void)
{
    static const uint8_t reg_mask[8][8]={
        {255,255,255,255,255,255,255,255},
        {255,255,255,255,0x33,0x7f,255,255},
        {255,255,255,255,0,2,0,0},
        {255,255,255,255,0x3f,255,255,0},
        {255,255,255,255,255,255,255,255},
        {255,255,255,255,255,255,0,0},
        {255,255,255,255,255,255,255,255},
        {255,255,255,255,1,255,255,0},
    };
    static const uint8_t sizes32[8][8]={
        {4,4,4,4,4,4,4,4}, {4,0,4,4,28,2,28,2},
        {4,4,4,4,4,4,4,4}, {4,4,4,4,0,10,0,10},
        {8,8,8,8,8,8,8,8}, {8,8,8,8,108,0,108,2},
        {2,2,2,2,2,2,2,2}, {2,2,2,2,10,8,10,8},
    };
    const uint8_t store_mask[8]={0,0xcc,0,0x8e,0,0xce,0,0xce};
    for(unsigned w=16;w<=32;w*=2) for(unsigned addr=16;addr<=32;addr*=2)
    for(unsigned op=0;op<8;op++) for(unsigned m=0;m<256;m++) {
        uint8_t p[15]={0};unsigned n=0;
        if(w==16)p[n++]=0x66;
        if(addr==16)p[n++]=0x67;
        p[n++]=0x64;p[n++]=(uint8_t)(0xd8+op);p[n++]=(uint8_t)m;
        const unsigned group=(m>>3)&7u,rm=m&7u,mod=m>>6;
        if(mod!=3) {
            if(addr==32&&rm==4)p[n++]=0x24; /* [ESP], no index */
            if(mod==1)n++;
            else if(mod==2||(mod==0&&rm==(addr==16?6u:5u)))n+=addr/8u;
        }
        unsigned bytes=sizes32[op][group];
        if(w==16&&op==1&&(group==4||group==6))bytes=14;
        if(w==16&&op==5&&(group==4||group==6))bytes=94;
        bool ok=mod==3?((reg_mask[op][group]>>rm)&1u)!=0:bytes!=0;
        pm32_insn_t in;
        if(ok) {
            in=check(p,n,0x12345678u,PM32_FPU);
            assert(in.sub==(op|(group<<3))&&in.width==w&&in.addr_width==addr);
            assert(in.a.kind==(mod==3?PM32_REG:PM32_MEM));
            if(mod==3)assert(in.a.reg==rm);
            else {
                bool wr;
                assert(in.ea.seg==PM32_FS);
                assert(pm32_fpu_mem_bytes(in.sub,w,&wr)==bytes);
                assert(wr==(((store_mask[op]>>group)&1u)!=0));
            }
        } else assert(!pm32_decode(p,n,0x12345678u,&in));
    }
    const pm32_insn_t wait=CHECK(PM32_FPU,0x9b);
    assert(wait.sub==PM32_FPU_WAIT&&wait.a.kind==PM32_NONE);
}
static bool stop_ip(void *context,uint32_t ip)
{
    return ip==*(const uint32_t *)context;
}
static void check_graph(void)
{
    const uint8_t loop[]={0x31,0xc0,0x40,0x83,0xf8,0x10,0x75,0xfa,0xcd,0x21};
    pm32_graph_t g;assert(pm32_discover(loop,sizeof loop,0x12340000,0x12340000,&g));
    assert(g.count==5&&g.nodes[3].taken==1&&g.nodes[3].fall==4);
    assert(g.nodes[4].insn.op==PM32_TRAP&&g.nodes[4].fall==PM32_NO_EDGE);
    const uint8_t call[]={0xe8,1,0,0,0,0x90,0xc3};
    assert(pm32_discover(call,sizeof call,0x200000,0x200000,&g)&&g.count==1);
    assert(g.nodes[0].insn.target==0x200006&&g.nodes[0].taken==PM32_NO_EDGE&&g.nodes[0].fall==PM32_NO_EDGE);
    /* Only the cache path joins the local procedure. The conditional
     * return block closes the loop without expanding the other successor. */
    const uint32_t base=0x200000;
    const uint8_t local[]={0xe8,5,0,0,0,0x49,0x75,0xf8,0x90,0xc3,0x40,0xc3};
    assert(pm32_discover_fill(local,sizeof local,base,base,&g,NULL,NULL,NULL,NULL));
    assert(g.count==5 && g.nodes[0].taken==1 && g.nodes[0].fall==3);
    assert(g.nodes[1].fall==2 && g.nodes[2].insn.op==PM32_RET);
    assert(g.nodes[2].taken==3 && g.nodes[2].insn.target==base+5);
    assert(g.nodes[3].fall==4 && g.nodes[4].taken==0 && g.nodes[4].fall==PM32_NO_EDGE);
    /* A truncated, published or non-leaf target leaves no partial edges. */
    const unsigned offsets[]={5,10,11};
    for(unsigned k=0;k<sizeof offsets/sizeof offsets[0];k++) {
        uint32_t published=base+offsets[k];
        assert(pm32_discover_fill(local,sizeof local,base,base,&g,stop_ip,&published,NULL,NULL));
        assert(g.count==1 && g.nodes[0].taken==PM32_NO_EDGE && g.nodes[0].fall==PM32_NO_EDGE);
    }
    assert(pm32_discover_fill(local,sizeof local-1,base,base,&g,NULL,NULL,NULL,NULL));
    assert(g.count==1 && g.nodes[0].taken==PM32_NO_EDGE);
    const uint8_t nested[]={0xe8,1,0,0,0,0xc3,0xe8,0,0,0,0,0xc3};
    assert(pm32_discover_fill(nested,sizeof nested,base,base,&g,NULL,NULL,NULL,NULL)&&g.count==1);
    const uint8_t narrow[]={0x66,0xe8,1,0,0xc3,0x40,0xc3};
    assert(pm32_discover_fill(narrow,sizeof narrow,0,0,&g,NULL,NULL,NULL,NULL)&&g.count==1);
    const uint8_t overlap[]={0xb8,0,0,0,0,0xeb,0xfb};
    assert(pm32_discover(overlap,sizeof overlap,0x200000,0x200000,&g)&&g.count==2&&g.nodes[1].taken==PM32_NO_EDGE);
    uint8_t nop[200];memset(nop,0x90,sizeof nop);
    assert(pm32_discover(nop,sizeof nop,0x200000,0x200000,&g)&&g.count==PM32_REGION_INSNS&&g.nodes[g.count-1].fall==PM32_NO_EDGE);
    assert(!pm32_discover(nop,sizeof nop,0xffffff80u,0xffffff80u,&g));
    assert(pm32_discover(nop,2,0xfffffffeu,0xfffffffeu,&g)&&g.count==2&&g.nodes[1].fall==PM32_NO_EDGE);
    assert(!pm32_discover(loop,sizeof loop,0x200000,0x1fffff,&g));
    /* A published instruction ends discovery; the root itself never does. */
    uint32_t stop_at=0x12340002;
    assert(pm32_discover_until(loop,sizeof loop,0x12340000,0x12340000,&g,stop_ip,&stop_at));
    assert(g.count==1&&g.nodes[0].fall==PM32_NO_EDGE);
    stop_at=0x12340000;
    assert(pm32_discover_until(loop,sizeof loop,0x12340000,0x12340000,&g,stop_ip,&stop_at)&&g.count==5);
    stop_at=0x12340008;
    assert(pm32_discover_until(loop,sizeof loop,0x12340000,0x12340000,&g,stop_ip,&stop_at));
    assert(g.count==4&&g.nodes[3].taken==1&&g.nodes[3].fall==PM32_NO_EDGE);
}
/* Audit against the instruction families in cpu.c, op_0f_386 and
 * op_0f_system, not against a modern x86 opcode table. 0F FF is a BIOS
 * escape which bios_escape_impl explicitly refuses in protected mode.
 * Test all 0F second bytes and ModR/M bytes for each size combination. */
static bool expected_0f(unsigned op,unsigned m)
{
    const unsigned group=(m>>3)&7u;
    const bool memory=m<192u;
    if(op>=0x80u&&op<=0x9fu) return true;
    switch(op) {
    case 0x00: return group<=5u;
    case 0x01: return (group<4u&&memory)||group==4u||group==6u;
    case 0x20: case 0x22: return !memory&&(group==0u||group==2u||group==3u);
    case 0x21: case 0x23: return !memory;
    case 0xb2: case 0xb4: case 0xb5: return memory;
    case 0xba: return group>=4u;
    case 0x02: case 0x03: case 0x06:
    case 0xa0: case 0xa1: case 0xa3: case 0xa4: case 0xa5:
    case 0xa8: case 0xa9: case 0xab: case 0xac: case 0xad: case 0xaf:
    case 0xb3: case 0xb6: case 0xb7: case 0xbb: case 0xbc: case 0xbd:
    case 0xbe: case 0xbf: return true;
    default: return false;
    }
}
static void check_opcode_coverage(void)
{
    unsigned primary=0, extended=0;
    pm32_insn_t in;
    for(unsigned sizes=0;sizes<4;sizes++) {
        uint8_t p[15]={0}; unsigned n=0;
        if(sizes&1u) p[n++]=0x66;
        if(sizes&2u) p[n++]=0x67;
        for(unsigned op=0;op<256;op++) {
            /* Prefix bytes are not standalone instruction families. */
            switch(op) {
            case 0x26: case 0x2e: case 0x36: case 0x3e: case 0x64: case 0x65:
            case 0x66: case 0x67: case 0xf0: case 0xf2: case 0xf3: continue;
            }
            memset(p+n,0,sizeof p-n);p[n]=(uint8_t)op;
            bool expected=op!=0xf1u;
#ifdef XRIP_NO_SALC
            if(op==0xd6u) expected=false;
#endif
            assert(pm32_decode(p,sizeof p,0x12345678u,&in)==expected);
            if(expected) { assert(in.len>n&&in.len<=15u); primary++; }
        }
        for(unsigned op=0;op<256;op++) for(unsigned m=0;m<256;m++) {
            memset(p+n,0,sizeof p-n);p[n]=0x0f;p[n+1]=(uint8_t)op;p[n+2]=(uint8_t)m;
            bool ok=pm32_decode(p,sizeof p,0x12345678u,&in);
            assert(ok==expected_0f(op,m));
            if(ok) {
                assert(in.len>=n+2u&&in.len<=15u);
                for(unsigned k=0;k<in.len;k++) {
                    pm32_insn_t out;
                    assert(!pm32_decode(p,k,0x12345678u,&out));
                }
            }
            extended++;
        }
    }
    uint8_t p[16]; memset(p,0x66,sizeof p);p[14]=0x90;
    assert(pm32_decode(p,15,0,&in)&&in.len==15&&in.width==16);
    for(unsigned k=0;k<15;k++) assert(!pm32_decode(p,k,0,&in));
    p[14]=0x66;p[15]=0x90;
    assert(!pm32_decode(p,sizeof p,0,&in));
    printf("PM32 opcode audit: %u canonical primary cases, %u extended cases OK\n",primary,extended);
}
int main(void)
{
    check_ea();check_ops();check_graph();check_fpu();check_opcode_coverage();
    pm32_insn_t io;
    io=CHECK(PM32_IO,0xe4,0x61);assert(io.width==8&&!io.sub&&io.a.imm==0x61);
    io=CHECK(PM32_IO,0x66,0xe7,0x80);assert(io.width==16&&io.sub&&io.a.imm==0x80);
    io=CHECK(PM32_IO,0xed);assert(io.width==32&&!io.sub&&io.a.reg==2&&io.a.width==16);
    io=CHECK(PM32_IO,0xef);assert(io.width==32&&io.sub&&io.a.reg==2);
    io=CHECK(PM32_STRING,0xf3,0x67,0x6d);assert(io.width==32&&io.rep==0xf3&&io.addr_width==16);
    io=CHECK(PM32_STRING,0x65,0x66,0xf2,0x6f);assert(io.width==16&&io.segment==PM32_GS&&io.rep==0xf2);
    io=CHECK(PM32_IF,0xfa);assert(!io.sub);
    io=CHECK(PM32_IF,0xfb);assert(io.sub==1);
    printf("PM32: %u exact decode cases (with all truncated prefixes) OK\n",cases);
    unsigned admitted=0;
    for(unsigned i=0;i<1000000;i++){
        unsigned n=1+rng()%15u;uint8_t *p=malloc(n);assert(p);
        for(unsigned j=0;j<n;j++)p[j]=(uint8_t)rng();
        pm32_insn_t in;memset(&in,0xa5,sizeof in);pm32_insn_t old;memcpy(&old,&in,sizeof old);
        if(pm32_decode(p,n,rng(),&in)){assert(in.len&&in.len<=n);admitted++;}
        else assert(!memcmp(&in,&old,sizeof in));
        free(p);
    }
    printf("PM32: 1000000 bounded random decodes (%u admitted) OK; CFG cases OK\n",admitted);
}
