/* MODEBENCH DOS wrapper: real-mode DOS, 386+, unpaged CPL0, no EMM386/DPMI.
 * The emulator initializes PIC master at 08h, slave at 70h and PIT0 at
 * 65536/1193182 s (src/pc.c); PIC bases and PIT are left untouched.
 * During the test only IRQ0 (BDA tick mirror) and, in the IRQ and MIX
 * phases, IRQ8 (RTC periodic interrupt, vector 70h) are unmasked. In real
 * mode an own IVT is loaded (LIDT), so no BIOS or TSR code runs on ticks.
 * The generator supplies run_all, irq_chain, drivers, segments and tables. */
.equ SEL_CODE,0x08
.equ SEL_DATA,0x10
.equ SEL_CODE16,0x18
.equ SEL_DATA16,0x20
.equ SEL_REL,0x28
.code16
.globl image_start
image_start:
    push cs
    pop ds
    smsw ax
    test al,1
    jnz incompatible
    cli
    mov ax,cs
    mov word ptr [real_pointer+2],ax
    mov word ptr [rp_rm_call+2],ax
    movzx ebx,ax
    shl ebx,4
    mov dword ptr [linear_base],ebx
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
    lea eax,[ebx+rm_ivt]
    mov dword ptr [rm_idtr+2],eax
    lea eax,[ebx+pm_entry]
    mov dword ptr [protected_pointer],eax
    lea eax,[ebx+rm_back]
    mov dword ptr [pp_rm_back],eax
    lea eax,[ebx+irq_stack_end]
    mov dword ptr [irq_stack_lin],eax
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
    mov al,0x0a
    out 0x70,al
    in al,0x71
    mov byte ptr [old_rtc_a],al
    mov al,0x0b
    out 0x70,al
    in al,0x71
    mov byte ptr [old_rtc_b],al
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

/* Real-mode IRQ0 for the RM phase: BDA tick and floppy motor counter. */
rm_timer:
    push ax
    push ds
    xor ax,ax
    mov ds,ax
    inc dword ptr [0x46c]
    cmp dword ptr [0x46c],0x1800b0
    jb rm_tick_ok
    mov dword ptr [0x46c],0
    inc byte ptr [0x470]
rm_tick_ok:
    cmp byte ptr [0x440],0
    je rm_motor_ok
    dec byte ptr [0x440]
    jne rm_motor_ok
    mov byte ptr [0x43f],0
rm_motor_ok:
    mov al,0x20
    out 0x20,al
    pop ds
    pop ax
rm_iret:
    iret

/* PM -> RM -> PM call (entered from rm_call): SI = near target in the
 * 16-bit image segment, DL != 0: STI with the own IVT. */
rm_call16:
    mov ax,SEL_DATA16
    mov ds,ax
    mov es,ax
    mov ss,ax
    mov esp,OFFSET FLAT:rm_stack_end
    mov eax,cr0
    and eax,0xfffffffe
    mov cr0,eax
    /* Far jump m16:16 to reload CS in real mode. */
    .byte 0xff,0x2e
    .word rp_rm_call
rm_call_real:
    mov ax,cs
    mov ds,ax
    mov es,ax
    mov ss,ax
    data32 lidt [rm_idtr]
    test dl,dl
    jz rm_call_cli
    sti
rm_call_cli:
    call si
    cli
    data32 lidt [idtr]
    mov eax,cr0
    or eax,1
    mov cr0,eax
    .byte 0x66,0xff,0x2e
    .word pp_rm_back
/* 32-bit far call from pm16_call: run the near 16-bit routine at SI. */
pm16_tramp:
    call si
    .byte 0x66,0xcb

.code32
pm_entry:
    mov ax,SEL_DATA
    mov ds,ax
    mov es,ax
    mov fs,ax
    mov gs,ax
    mov ss,ax
    lea esp,[ebx+pm_stack_end]
    cld
    call init_tables
    sti
    call run_all
    cli
    ljmp SEL_CODE16,OFFSET FLAT:normal16
pm_abort:
    cli
    ljmp SEL_CODE16,OFFSET FLAT:abort16
set_gate:
    mov word ptr [edi],ax
    mov word ptr [edi+2],SEL_CODE
    mov word ptr [edi+4],0x8e00
    shr eax,16
    mov word ptr [edi+6],ax
    ret
init_tables:
    lea edi,[ebx+idt]
    mov ecx,256
idt_loop:
    lea eax,[ebx+pm_abort]
    call set_gate
    add edi,8
    loop idt_loop
    lea edi,[ebx+idt+8*8]
    lea eax,[ebx+pm_timer]
    call set_gate
    lea edi,[ebx+idt+0x70*8]
    lea eax,[ebx+irq8]
    call set_gate
    movzx eax,word ptr [ebx+real_pointer+2]
    shl eax,16
    mov ax,OFFSET FLAT:rm_iret
    lea edi,[ebx+rm_ivt]
    mov ecx,256
    rep stosd
    mov ax,OFFSET FLAT:rm_timer
    mov dword ptr [ebx+rm_ivt+8*4],eax
    ret
/* Mirror the target BIOS BDA tick and floppy motor counter. */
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
/* IRQ8 (RTC periodic): DOS4GW-like handler shell. May interrupt PM32
 * code or PM16 code with a 16-bit stack; runs the synthetic chain on its
 * own flat stack with IF=0 throughout (interrupt gate). */
irq8:
    push ds
    push eax
    mov ax,SEL_REL
    mov ds,ax
    mov dword ptr [irq_esp],esp
    mov word ptr [irq_ss],ss
    mov ax,SEL_DATA
    mov ss,ax
    mov esp,dword ptr [irq_stack_lin]
    push es
    push fs
    push gs
    pushad
    mov ebx,dword ptr [linear_base]
    mov ds,ax
    mov es,ax
    cld
    mov eax,dword ptr [ebx+irq_mode]
    test eax,eax
    jz irq8_ack
    cmp eax,1
    jne irq8_run
    cmp dword ptr [ebx+irq_runs],IRQ_N
    jae irq8_ack
irq8_run:
    call irq_chain
irq8_ack:
    mov al,0x0c
    out 0x70,al
    in al,0x71
    mov al,0x20
    out 0xa0,al
    out 0x20,al
    popad
    pop gs
    pop fs
    pop es
    mov ax,SEL_REL
    mov ds,ax
    lss esp,FWORD PTR [irq_esp]
    pop eax
    pop ds
    iretd
/* SI = near target, DL = STI in real mode. Preserves EBX; flags restored. */
rm_call:
    pushfd
    cli
    mov dword ptr [ebx+rm_saved_esp],esp
    ljmp SEL_CODE16,OFFSET FLAT:rm_call16
rm_back:
    mov ax,SEL_REL
    mov ds,ax
    mov ebx,dword ptr [linear_base]
    mov ax,SEL_DATA
    mov ds,ax
    mov es,ax
    mov fs,ax
    mov gs,ax
    mov ss,ax
    mov esp,dword ptr [ebx+rm_saved_esp]
    popfd
    ret
/* SI = near 16-bit target, DI = top of its 16-bit stack (SEL_DATA16).
 * The flat ESP is kept on that stack: reentrant for IRQs. */
pm16_call:
    mov eax,esp
    mov cx,SEL_DATA16
    mov ss,cx
    movzx esp,di
    push eax
    mov ds,cx
    mov es,cx
    .byte 0x9a
    .long pm16_tramp
    .word SEL_CODE16
    pop eax
    mov cx,SEL_DATA
    mov ss,cx
    mov esp,eax
    mov ds,cx
    mov es,cx
    ret
/* AL = RTC rate code (32768 >> (rate-1) Hz): enable periodic IRQ8. */
rtc_start:
    pushfd
    cli
    mov ah,al
    mov al,0x0a
    out 0x70,al
    in al,0x71
    and al,0xf0
    or ah,al
    mov al,0x0a
    out 0x70,al
    mov al,ah
    out 0x71,al
    mov al,0x0b
    out 0x70,al
    in al,0x71
    or al,0x40
    mov ah,al
    mov al,0x0b
    out 0x70,al
    mov al,ah
    out 0x71,al
    mov al,0x0c
    out 0x70,al
    in al,0x71
    in al,0xa1
    and al,0xfe
    out 0xa1,al
    in al,0x21
    and al,0xfb
    out 0x21,al
    popfd
    ret
rtc_stop:
    pushfd
    cli
    mov al,0x0b
    out 0x70,al
    in al,0x71
    and al,0xbf
    mov ah,al
    mov al,0x0b
    out 0x70,al
    mov al,ah
    out 0x71,al
    in al,0xa1
    or al,1
    out 0xa1,al
    in al,0x21
    or al,4
    out 0x21,al
    mov al,0x0c
    out 0x70,al
    in al,0x71
    popfd
    ret
tick_start:
    mov eax,dword ptr [0x46c]
    mov dword ptr [ebx+start_tick],eax
    ret
/* EAX = elapsed BIOS ticks since tick_start. */
tick_stop:
    mov eax,dword ptr [0x46c]
    sub eax,dword ptr [ebx+start_tick]
    jns tick_ok
    add eax,0x1800b0
tick_ok:
    ret
/* ECX = phase, EAX = checksum, EDX = extra, ESI = error count,
 * [cur_ticks] = elapsed ticks. */
store_result:
    mov edi,dword ptr [ebx+pass_index]
    imul edi,edi,PHASES
    add edi,ecx
    shl edi,4
    lea edi,[ebx+edi+results]
    mov dword ptr [edi+4],eax
    mov dword ptr [edi+8],edx
    mov dword ptr [edi+12],esi
    mov eax,dword ptr [ebx+cur_ticks]
    mov dword ptr [edi],eax
    ret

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
    mov esp,OFFSET FLAT:rm_stack_end
    mov byte ptr [failed],dl
    mov eax,cr0
    and eax,0xfffffffe
    mov cr0,eax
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
    mov al,0x0a
    out 0x70,al
    mov al,byte ptr [old_rtc_a]
    out 0x71,al
    mov al,0x0b
    out 0x70,al
    mov al,byte ptr [old_rtc_b]
    out 0x71,al
    mov al,0x0c
    out 0x70,al
    in al,0x71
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
    mov dx,OFFSET FLAT:msg_title
    call puts
    mov eax,PASSES
    call dec32
    mov dx,OFFSET FLAT:msg_newline
    call puts
    mov si,OFFSET FLAT:results
    mov word ptr [rep_pass],1
report_pass:
    mov word ptr [rep_phase],0
report_phase:
    mov dx,OFFSET FLAT:msg_p
    call puts
    movzx eax,word ptr [rep_pass]
    call dec32
    mov bx,word ptr [rep_phase]
    shl bx,1
    mov dx,word ptr [phase_name+bx]
    call puts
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
    shl bx,1
    mov eax,dword ptr [si]
    mov ecx,dword ptr [phase_ksteps+bx]
    call rate32
    mov dx,OFFSET FLAT:msg_checksum
    call puts
    mov eax,dword ptr [si+4]
    call hex32
    shr bx,1
    mov ax,word ptr [phase_kind+bx]
    test ax,ax
    jz report_status_check
    mov dx,OFFSET FLAT:msg_irqs
    call puts
    mov eax,dword ptr [si+8]
    call dec32
    cmp word ptr [phase_kind+bx],1
    jne report_status_check
    mov dx,OFFSET FLAT:msg_us
    call puts
    mov eax,dword ptr [si]
    mov ecx,54925
    mul ecx
    mov ecx,dword ptr [si+8]
    test ecx,ecx
    jz report_status_check
    div ecx
    call dec32
report_status_check:
    shl bx,1
    mov eax,dword ptr [phase_expect+bx]
    cmp dword ptr [si+4],eax
    jne report_bad
    cmp dword ptr [si+12],0
    jne report_bad
    cmp dword ptr [si],0
    je report_bad
    mov dx,OFFSET FLAT:msg_ok
    jmp report_status
report_bad:
    mov byte ptr [failed],1
    mov dx,OFFSET FLAT:msg_bad
    call puts
    mov dx,OFFSET FLAT:msg_err
    call puts
    mov eax,dword ptr [si+12]
    call dec32
    mov dx,OFFSET FLAT:msg_newline
report_status:
    call puts
    add si,16
    inc word ptr [rep_phase]
    cmp word ptr [rep_phase],PHASES
    jb report_phase
    inc word ptr [rep_pass]
    cmp word ptr [rep_pass],PASSES
    jbe report_pass
    /* Aggregate passes 2..N per phase (total work / total ticks). */
    cmp byte ptr [failed],0
    jne report_exit
    cmp word ptr [rep_pass],3
    jb report_exit
    mov word ptr [rep_phase],0
aggregate_phase:
    mov bx,word ptr [rep_phase]
    shl bx,1
    mov dx,word ptr [phase_name+bx]
    mov ax,dx
    mov dx,OFFSET FLAT:msg_agg
    call puts
    mov dx,ax
    call puts
    mov si,word ptr [rep_phase]
    shl si,4
    add si,OFFSET FLAT:results+PHASES*16
    xor eax,eax
    mov cx,PASSES-1
aggregate_sum:
    add eax,dword ptr [si]
    add si,PHASES*16
    loop aggregate_sum
    push eax
    mov dx,OFFSET FLAT:msg_ticks
    call puts
    call dec32
    mov dx,OFFSET FLAT:msg_rate
    call puts
    pop eax
    shl bx,1
    mov ecx,dword ptr [phase_ksteps+bx]
    imul ecx,ecx,PASSES-1
    call rate32
    mov dx,OFFSET FLAT:msg_newline
    call puts
    inc word ptr [rep_phase]
    cmp word ptr [rep_phase],PHASES
    jb aggregate_phase
report_exit:
    mov al,byte ptr [failed]
    mov ah,0x4c
    int 0x21
report_abort:
    mov dx,OFFSET FLAT:msg_fault
    call puts
    mov ax,0x4c03
    int 0x21
puts:
    pushad
    mov ah,9
    int 0x21
    popad
    ret
putc:
    pushad
    mov ah,2
    int 0x21
    popad
    ret
hex32:
    pushad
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
    call putc
    loop hex_loop
    popad
    ret
/* Print an unsigned 32-bit number, preserving all registers. */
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
/* EAX = BIOS ticks. Seconds rounded to hundredths; one tick is
 * 65536 / 1193182 s. */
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
    call putc
    pop ax
    aam
    add ax,0x3030
    push ax
    mov dl,ah
    call putc
    pop ax
    mov dl,al
    call putc
    popad
    ret
/* EAX = elapsed ticks, ECX = completed work units (thousands of steps).
 * floor(units * 1193182 / 65536 / ticks); zero ticks are invalid. */
rate32:
    pushad
    test eax,eax
    jz rate_invalid
    mov ebx,eax
    mov eax,ecx
    mov ecx,1193182
    mul ecx
    mov ecx,65536
    div ecx
    xor edx,edx
    div ebx
    call dec32
    jmp rate_done
rate_invalid:
    mov dx,OFFSET FLAT:msg_na
    call puts
rate_done:
    popad
    ret
msg_title: .ascii "MODEBENCH v2 passes=$"
msg_p: .ascii "P$"
msg_agg: .ascii "P2-N $"
msg_ticks: .ascii " ticks=$"
msg_time: .ascii " t=$"
msg_rate: .ascii " ksteps/s=$"
msg_checksum: .ascii " ck=$"
msg_irqs: .ascii " irqs=$"
msg_us: .ascii " us/irq=$"
msg_na: .ascii "N/A$"
msg_ok: .ascii " OK\r\n$"
msg_bad: .ascii " FAIL err=$"
msg_err: .ascii "$"
msg_newline: .ascii "\r\n$"
msg_fault: .ascii "MODEBENCH: unexpected protected-mode exception\r\n$"
msg_incompatible: .ascii "MODEBENCH: requires real-mode DOS (no EMM386/DPMI)\r\n$"
