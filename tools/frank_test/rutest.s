/* GNU as --32 rutest.s -o rutest.o
 * ld -m elf_i386 --oformat binary -Ttext 0x100 -o RUTEST.COM rutest.o
 * Exercise DOS writes over FRANK cells without a mode set or font change.
 * 80x25 colour text, page 0. Leave the command prompt area alone. */
.code16
.global _start
_start:
    mov $0x0f,%ah
    int $0x10
    cmp $80,%ah
    jne unsupported
    and $0x7f,%al
    cmp $3,%al
    jne unsupported
    test %bh,%bh
    jnz unsupported
    mov $0xb800,%ax
    mov %ax,%es
    xor %di,%di
    cld
    mov $18,%dx
row:
    mov $sample,%si
    mov $0x1e,%ah
    mov $(end-sample),%cx
letter:
    lodsb
    stosw
    loop letter
    mov $0x1f20,%ax
    mov $(80-(end-sample)),%cx
    rep stosw
    dec %dx
    jnz row
    xor %ah,%ah
    int $0x16
    mov $0x4c00,%ax
    int $0x21
unsupported:
    mov $0x4c01,%ax
    int $0x21
sample:
    .ascii "CP866  "
    /* Привет, мир! */
    .byte 0x8f,0xe0,0xa8,0xa2,0xa5,0xe2,0x2c,0x20,0xac,0xa8,0xe0,0x21
    .ascii "  "
    .irp c,0x80,0x88,0x90,0x98,0xe0,0xe8
    .byte \c,\c+1,\c+2,\c+3,\c+4,\c+5,\c+6,\c+7
    .endr
end:
