/* Real DOS, 386+, unpaged CPL0. Self-contained MZ loader for murm386.
 * The emulator initializes PIC master at 08h, slave at 70h and PIT0 at
 * 65536/1193182 seconds (src/pc.c). We leave PIC bases and PIT untouched.
 * Only IRQ0 is enabled during the fixed-work test. No DOS or BIOS services
 * are called while PE=1. Run only in the target emulator, without TSRs
 * requiring their own interrupt service or a DPMI/EMM386 virtual machine. */
.equ SEL_CODE,0x08
.equ SEL_DATA,0x10
.equ SEL_CODE16,0x18
.equ SEL_DATA16,0x20
.equ SEL_REL,0x28
.globl image_start
image_start:
    push cs
    pop ds
    smsw ax
    test al,1
    jnz incompatible
.ifdef JITBENCH
    call bench_rm
.endif
    cli
    mov ax,cs
    mov word ptr [real_pointer+2],ax
    movzx ebx,ax
    shl ebx,4
    mov dword ptr [linear_base],ebx
    /* 16-bit code/data for the return to real mode; 32-bit data model
       with nonzero base for sampled segmented PM32 blocks. */
    mov eax,ebx
    shr eax,16
    mov word ptr [gdt_code16+2],bx
    mov byte ptr [gdt_code16+4],al
    mov word ptr [gdt_data16+2],bx
    mov byte ptr [gdt_data16+4],al
    mov word ptr [gdt_relative+2],bx
    mov byte ptr [gdt_relative+4],al
    lea eax,[ebx+gdt]
    mov dword ptr [gdtr+2],eax
    lea eax,[ebx+idt]
    mov dword ptr [idtr+2],eax
    lea eax,[ebx+pm_entry]
    mov dword ptr [protected_pointer],eax
    /* Default gates lead to the failure return. IRQ0 is vector 08h
       on this emulator. A #DF also uses vector 08h; no faults are expected. */
    lea eax,[ebx+pm_abort]
    mov edx,eax
    shr edx,16
    mov di,OFFSET FLAT:idt
    mov cx,256
idt_loop:
    mov word ptr [di],ax
    mov word ptr [di+2],SEL_CODE
    mov word ptr [di+4],0x8e00
    mov word ptr [di+6],dx
    add di,8
    loop idt_loop
    lea eax,[ebx+pm_timer]
    mov word ptr [idt+8*8],ax
    shr eax,16
    mov word ptr [idt+8*8+6],ax
    data32 sgdt [old_gdtr]
    data32 sidt [old_idtr]
    in al,0x92
    mov byte ptr [old_a20],al
    and al,0xfe
    or al,2
    out 0x92,al
    in al,0x21
    mov byte ptr [old_pic_master],al
    in al,0xa1
    mov byte ptr [old_pic_slave],al
    mov al,0xff
    out 0xa1,al
    mov al,0xfe
    out 0x21,al
    data32 lgdt [gdtr]
    data32 lidt [idtr]
    mov eax,cr0
    or eax,1
    mov cr0,eax
    /* Far jump m16:32, DS still has the original real-mode base. */
    .byte 0x66,0xff,0x2e
    .word protected_pointer
incompatible:
    mov dx,OFFSET FLAT:msg_incompatible
    mov ah,9
    int 0x21
    mov ax,0x4c02
    int 0x21

.code32
pm_entry:
    mov ax,SEL_DATA
    mov ds,ax
    mov es,ax
    mov fs,ax
    mov gs,ax
    mov ss,ax
    lea esp,[ebx+rm_stack_end]
    cld
    sti
    call run_all
    cli
    ljmp SEL_CODE16,OFFSET FLAT:normal16
pm_abort:
    cli
    ljmp SEL_CODE16,OFFSET FLAT:abort16
/* Mirror the target BIOS BDA tick and floppy motor counter; do not invoke
 * INT 1Ch or other real-mode TSR code in protected mode. */
pm_timer:
    push eax
    push ds
    mov ax,SEL_DATA
    mov ds,ax
    inc dword ptr [0x46c]
    cmp dword ptr [0x46c],0x1800b0
    jb pm_tick_ok
    mov dword ptr [0x46c],0
    inc byte ptr [0x470]
pm_tick_ok:
    cmp byte ptr [0x440],0
    je pm_motor_ok
    dec byte ptr [0x440]
    jne pm_motor_ok
    mov byte ptr [0x43f],0
pm_motor_ok:
    mov al,0x20
    out 0x20,al
    pop ds
    pop eax
    iretd

.code16
normal16:
    xor dx,dx
    jmp leave16
abort16:
    mov dx,1
leave16:
    mov ax,SEL_DATA16
    mov ds,ax
    mov es,ax
    mov ss,ax
    mov sp,OFFSET FLAT:rm_stack_end
    mov byte ptr [failed],dl
    mov eax,cr0
    and eax,0xfffffffe
    mov cr0,eax
    /* Far jump m16:16 to reload CS in real mode. */
    .byte 0xff,0x2e
    .word real_pointer
real_return:
    push cs
    pop ds
    push cs
    pop es
    push cs
    pop ss
    mov sp,OFFSET FLAT:rm_stack_end
    mov ax,cs
    mov fs,ax
    mov gs,ax
    data32 lidt [old_idtr]
    data32 lgdt [old_gdtr]
    mov al,byte ptr [old_pic_slave]
    out 0xa1,al
    mov al,byte ptr [old_pic_master]
    out 0x21,al
    mov al,byte ptr [old_a20]
    and al,0xfe
    out 0x92,al
    sti
    cmp byte ptr [failed],0
    jne report_abort
.ifdef JITBENCH
    jmp bench_report
.else
    mov dx,OFFSET FLAT:msg_title
    call puts
    mov eax,BANKS
    call dec32
    mov dx,OFFSET FLAT:msg_work
    call puts
    mov eax,WINDOWS_PER_PASS
    call dec32
    mov dx,OFFSET FLAT:msg_expected
    call puts
    mov eax,EXPECTED
    call hex32
    mov dx,OFFSET FLAT:msg_newline
    call puts
    mov si,OFFSET FLAT:results
    mov cx,PASSES
report_loop:
    push cx
    mov dx,OFFSET FLAT:msg_ticks
    call puts
    mov eax,dword ptr [si]
    call dec32
    mov dx,OFFSET FLAT:msg_time
    call puts
    mov eax,dword ptr [si]
    call seconds32
    mov dx,OFFSET FLAT:msg_rate
    call puts
    mov eax,dword ptr [si]
    mov ebx,WINDOWS_PER_PASS
    call rate32
    mov dx,OFFSET FLAT:msg_checksum
    call puts
    mov eax,dword ptr [si+4]
    call hex32
    cmp dword ptr [si+4],EXPECTED
    jne report_bad
    cmp dword ptr [si],0
    je report_bad
    mov dx,OFFSET FLAT:msg_ok
    jmp report_status
report_bad:
    mov byte ptr [failed],1
    mov dx,OFFSET FLAT:msg_bad
report_status:
    call puts
    add si,8
    pop cx
    loop report_loop
    /* Do not summarize an invalid run.  Passes 2..5 use aggregate
       throughput: total fixed work / total elapsed ticks. */
    cmp byte ptr [failed],0
    jne report_exit
    xor eax,eax
    mov si,OFFSET FLAT:results+8
    mov cx,PASSES-1
repeat_sum:
    add eax,dword ptr [si]
    add si,8
    loop repeat_sum
    push eax
    mov dx,OFFSET FLAT:msg_repeat
    call puts
    pop eax
    mov ebx,WINDOWS_PER_PASS*(PASSES-1)
    call rate32
    mov dx,OFFSET FLAT:msg_newline
    call puts
.endif
report_exit:
    mov al,byte ptr [failed]
    mov ah,0x4c
    int 0x21
.ifndef JITPM
report_abort:
.endif
    mov dx,OFFSET FLAT:msg_fault
    call puts
    mov ax,0x4c03
    int 0x21
puts:
    push ax
    mov ah,9
    int 0x21
    pop ax
    ret
hex32:
    push cx
    mov cx,8
hex_loop:
    rol eax,4
    mov dl,al
    and dl,15
    add dl,'0'
    cmp dl,'9'
    jbe hex_digit
    add dl,7
hex_digit:
    push eax
    push cx
    mov ah,2
    int 0x21
    pop cx
    pop eax
    loop hex_loop
    pop cx
    ret
/* Print an unsigned 32-bit number, preserving all registers.  The
 * decimal buffer is used only after the timed PM32 scenario. */
dec32:
    pushad
    mov di,OFFSET FLAT:decimal_buffer+10
    mov byte ptr [di],'$'
    mov ebx,10
dec_loop:
    xor edx,edx
    div ebx
    add dl,'0'
    dec di
    mov byte ptr [di],dl
    test eax,eax
    jne dec_loop
    mov dx,di
    call puts
    popad
    ret
/* EAX = BIOS ticks.  Round seconds to hundredths, using a 64-bit
 * intermediate.  One tick is 65536 / 1193182 seconds. */
seconds32:
    pushad
    mov ecx,6553600
    mul ecx
    add eax,596591
    adc edx,0
    mov ecx,1193182
    div ecx
    xor edx,edx
    mov ecx,100
    div ecx
    push dx
    call dec32
    mov dl,'.'
    mov ah,2
    int 0x21
    pop ax
    aam
    add ax,0x3030
    push ax
    mov dl,ah
    mov ah,2
    int 0x21
    pop ax
    mov dl,al
    mov ah,2
    int 0x21
    popad
    ret
/* EAX = elapsed ticks, EBX = completed window invocations.
 * floor(windows * 1193182 / 65536 / ticks).  Division in two
 * stages gives the same integer result and avoids overflow of
 * ticks*65536.  Zero ticks are invalid, not infinite throughput. */
rate32:
    pushad
    test eax,eax
    jz rate_invalid
    mov ecx,eax
    mov eax,ebx
    mov ebx,1193182
    mul ebx
    mov ebx,65536
    div ebx
    xor edx,edx
    div ecx
    call dec32
    jmp rate_done
rate_invalid:
    mov dx,OFFSET FLAT:msg_na
    call puts
rate_done:
    popad
    ret
msg_title: .ascii "PMBENCH v2 banks=$"
msg_work: .ascii " windows/pass=$"
msg_expected: .ascii " expected=$"
msg_ticks: .ascii "ticks=$"
msg_time: .ascii " time=$"
msg_rate: .ascii " s windows/s=$"
msg_repeat: .ascii "Passes 2-5 aggregate windows/s=$"
msg_na: .ascii "N/A$"
msg_checksum: .ascii " checksum=$"
msg_ok: .ascii " OK\r\n$"
msg_bad: .ascii " FAIL\r\n$"
msg_newline: .ascii "\r\n$"
.ifdef JITBENCH
msg_fault: .ascii "JITBENCH: unexpected protected-mode exception\r\n$"
msg_incompatible: .ascii "JITBENCH: requires real-mode DOS (no EMM386/DPMI)\r\n$"
.else
msg_fault: .ascii "PMBENCH: unexpected protected-mode exception\r\n$"
msg_incompatible: .ascii "PMBENCH: requires real-mode DOS (no EMM386/DPMI)\r\n$"
.endif
/* DOS loads the image at a paragraph, not necessarily a page boundary.
 * Leave a FULL page between executable bytes and writable data, rather
 * than merely aligning the image-relative offset. */
.zero 4096
.balign 8
gdt:
    .quad 0
    .quad 0x00cf9a000000ffff
    .quad 0x00cf92000000ffff
gdt_code16: .quad 0x00009a000000ffff
gdt_data16: .quad 0x000092000000ffff
gdt_relative: .quad 0x00cf92000000ffff
gdt_end:
gdtr: .word gdt_end-gdt-1
    .long 0
idtr: .word 256*8-1
    .long 0
old_gdtr: .zero 6
old_idtr: .zero 6
protected_pointer: .long 0
    .word SEL_CODE
real_pointer: .word real_return,0
old_a20: .byte 0
old_pic_master: .byte 0
old_pic_slave: .byte 0
failed: .byte 0
decimal_buffer: .zero 11
.balign 4
linear_base: .long 0
results: .zero PASSES*8
.balign 8
idt: .zero 256*8
.balign 16
rm_stack: .zero 8192
rm_stack_end:
/* The stack grows down from rm_stack_end; separate its writable top
 * from the generated PM32 code which follows this wrapper. */
.zero 4096
