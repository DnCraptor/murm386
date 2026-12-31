@ setjmp/longjmp for cc1 on frank-dev (Cortex-M33, Thumb-2, FPU registers saved)
	.syntax unified
	.cpu cortex-m33
	.fpu fpv5-sp-d16
	.thumb
	.text
	.global setjmp
	.type setjmp, %function
	.thumb_func
setjmp:
	mov r2, sp
	stmia r0!, {r4-r11}
	str r2, [r0], #4
	str lr, [r0], #4
	vstmia r0, {s16-s31}
	movs r0, #0
	bx lr
	.global longjmp
	.type longjmp, %function
	.thumb_func
longjmp:
	ldmia r0!, {r4-r11}
	ldr r2, [r0], #4
	mov sp, r2
	ldr lr, [r0], #4
	vldmia r0, {s16-s31}
	movs r0, r1
	it eq
	moveq r0, #1
	bx lr
