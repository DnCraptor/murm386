/* What 16-bit compilers emit: frames, far pointers, 32-bit sums in pairs of
 * words, table lookups, shifts, near and far calls. */
    .code16
    .org 0
start:
    movw $40, %cx
main_loop:
    pushw %cx
    movw $12, %ax
    pushw %ax
    pushw %cx
    call work
    addw $4, %sp
    lcall $0x1000, $(far_sum + 0x100)
    popw %cx
    decw %cx
    jnz main_loop
    hlt

work:                       /* work(a, n) */
    pushw %bp
    movw %sp, %bp
    subw $8, %sp
    pushw %si
    pushw %di
    movw $0, -2(%bp)
    movw $0, -4(%bp)
    xorw %si, %si
1:  movw 6(%bp), %ax
    cmpw %ax, %si
    jge 2f
    movw %si, %bx
    shlw $1, %bx
    movw 0x200(%bx), %ax
    addw 4(%bp), %ax
    movw %ax, 0x200(%bx)
    cwtd
    addw %ax, -4(%bp)
    adcw %dx, -2(%bp)
    movw -4(%bp), %ax
    movw -2(%bp), %dx
    sarw $1, %dx
    rcrw $1, %ax
    movw %ax, %es:0x40(%bx)
    movb %es:0x41(%bx), %al
    xorb %ah, %ah
    andw $0x7f, %ax
    movw %ax, %di
    testb $1, 0x100(%di)
    jz 3f
    incw %di
3:  incw %si
    jmp 1b
2:  movw -4(%bp), %ax
    popw %di
    popw %si
    movw %bp, %sp
    popw %bp
    ret

far_sum:
    pushw %bp
    movw %sp, %bp
    pushw %ds
    lesw 0x80, %bx
    movw $0x4000, %ax
    movw %ax, %es
    movw $8, %cx
    movw $0, %bx
1:  movw %es:(%bx), %ax
    addw %ax, 0x90
    addw $2, %bx
    loop 1b
    popw %ds
    popw %bp
    lret
