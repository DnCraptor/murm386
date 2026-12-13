/* RP2350 only. The caller is on MSP. A private MSP recovery frame is
 * retained while the APP uses PSP; leave() discards even a replaced PSP.
 * No global recovery pointer. The runtime serializes APP invocations. */
.syntax unified
.thumb
.text
.align 2
.global pmapp_enter
.type pmapp_enter,%function
.thumb_func
pmapp_enter:
    mrs r12, control
    tst r12, #2
    bne 2f                       /* do not enter from PSP */
    push {r4-r11,lr}
    mov r4, r12                   /* CONTROL before any FP instruction */
#if defined(__ARM_FP) && __ARM_FP
    vpush {d8-d15}
#endif
    mrs r5, psp
    mrs r6, psplim
    mrs r7, primask
    push {r4-r8}                  /* total frame remains 8-byte aligned */
    cpsid i
    movs r4, #0
    msr psplim, r4
    msr psp, r2
    msr psplim, r3
    mrs r4, control
    orr r4, r4, #2
    mov r12, r0
    mov r0, r1
    msr control, r4
    isb
    msr primask, r7
    dsb
    isb
    blx r12
    b 1f
2:  movs r0, #1
    rsbs r0, r0, #0
    bx lr
.size pmapp_enter, .-pmapp_enter

.global pmapp_leave
.type pmapp_leave,%function
.thumb_func
pmapp_leave:
1:  cpsid i                       /* r0 = return/leave status */
    mrs r1, msp
    ldr r2, [r1]                  /* saved CONTROL */
    msr control, r2               /* select MSP, not APP's possibly changed PSP */
    isb
    pop {r4-r8}
    movs r1, #0
    msr psplim, r1
    msr psp, r5
    msr psplim, r6
#if defined(__ARM_FP) && __ARM_FP
    vpop {d8-d15}
#endif
    msr control, r4               /* restore FPCA as well */
    isb
    mov r12, r7
    pop {r4-r11,lr}
    msr primask, r12
    bx lr
.size pmapp_leave, .-pmapp_leave
