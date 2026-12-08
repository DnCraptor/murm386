#ifndef VBE8_MOCK_DOS_H
#define VBE8_MOCK_DOS_H
#include <stdint.h>
union REGS {
    struct { uint16_t ax, bx; } w;
    struct { uint8_t al, ah, bl, bh; } h;
};
int int386(int interrupt, const union REGS *in, union REGS *out);
#endif
