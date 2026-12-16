/* Four independent timed rows. DI/EDI points at the current counter,
 * SI/ESI holds the previous BIOS tick, BP/EBP counts observed edges.
 * Each row is 6 warm-up ticks followed by 3 contiguous 12-tick samples.
 * Each bank executes one chunk before moving to the next copy. */
.equ WARM,6
.equ WINDOW,12
.equ TOTAL,WARM+3*WINDOW

.ifdef JITPRE
/* Append offsets in a separate subsection. The timed bytes, including
 * all short/near branches, stay at exactly the JITAB addresses. */
.subsection 1
pre_roots:
.previous
.endif
.macro preset bits,banks
.ifdef JITPRE
.if (\bits == 32) && (\banks == 64)
8:
    .subsection 1
    .word 8b
    .previous
.endif
.endif
.endm

.macro kernel bits,a,b,c,d,sp,bp,banks
    preset \bits,\banks
    push \bp
    mov \bp,\sp
    push 7
    mov \a,0x321
    mov \b,0x4567
    mov \c,32
1:
    add \a,\b
    xor \a,\c
    rol \a,3
    add [\bp-\bits/8],\a
    mov \d,[\bp-\bits/8]
    xor \b,\d
    test \b,4
    jz 2f
    sub \a,\d
    jmp 3f
2:
    add \b,\c
3:
    call 4f
    dec \c
    jnz 1b
    preset \bits,\banks
    pop \d
    pop \bp
    cmp \a,A\bits
    jne bad\bits
    cmp \b,B\bits
    jne bad\bits
    cmp \d,X\bits
    jne bad\bits
    jmp 5f
4:
    xor \a,\b
    add \a,17
    ret
5:
.endm

.macro row bits,banks,a,b,c,d,sp,bp,si,di,timer
    xor \bp,\bp
    mov \si,\timer
sync\@:
    mov \a,\timer
    cmp \a,\si
    je sync\@
    mov \si,\a
again\@:
    .rept \banks
        kernel \bits,\a,\b,\c,\d,\sp,\bp,\banks
        inc dword ptr [\di]
        mov \a,\timer
        cmp \a,\si
        je 6f
        call edge\bits
        cmp \bp,TOTAL
        je done\@
6:
    .endr
    jmp again\@
done\@:
.endm

/* Fail closed on a skipped tick, including a midnight discontinuity.
 * Both the warm-up and the last measured sample have real counters. */
.macro edge bits,a,bp,si,di
edge\bits:
    inc \si
    cmp \a,\si
    jne missed\bits
    inc \bp
    cmp \bp,WARM
    je 1f
    cmp \bp,WARM+WINDOW
    je 1f
    cmp \bp,WARM+2*WINDOW
    je 1f
    cmp \bp,TOTAL
    jne 2f
1:
    add \di,4
2:
    ret
missed\bits:
    pop \a
    jmp bad\bits
.endm

.code16
.ifndef JITPM
bench_rm:
.endif
    xor ax,ax
    mov es,ax
    sti
    mov di,OFFSET FLAT:results
    row 16,1,ax,bx,cx,dx,sp,bp,si,di,es:[0x46c]
    row 16,64,ax,bx,cx,dx,sp,bp,si,di,es:[0x46c]
    ret
    edge 16,ax,bp,si,di
bad16:
    mov dword ptr [di],0
    jmp bench_invalid

/* Keep the two code modes on different guest pages. */
.zero 4096
.code32
.ifndef JITPM
run_all:
.endif
    lea edi,[ebx+results+32]
    row 32,1,eax,ebx,ecx,edx,esp,ebp,esi,edi,[0x46c]
pm_wide:
    row 32,64,eax,ebx,ecx,edx,esp,ebp,esi,edi,[0x46c]
    ret
    edge 32,eax,ebp,esi,edi
bad32:
    mov dword ptr [edi],0
    ret

.code16
.ifndef JITPM
bench_report:
.endif
    mov si,OFFSET FLAT:results
    mov cx,16
1:
    cmp dword ptr [si],0
    je bench_invalid
    add si,4
    loop 1b
    mov dx,OFFSET FLAT:heading
    call puts
    mov si,OFFSET FLAT:results
    mov di,OFFSET FLAT:labels
next_row:
    mov dx,di
    call puts
    add di,9
    add si,4
print_samples:
    xor ebp,ebp
    mov cx,3
sample:
    mov eax,dword ptr [si]
    add ebp,eax
    call number
    add si,4
    loop sample
.ifndef JITWARM
    mov eax,ebp
    call number
.endif
    mov eax,ebp
    mov ecx,1193182
    mul ecx
    mov ecx,3*WINDOW*65536
    div ecx
    call number
.ifdef JITWARM
    call warm_stats
.endif
    mov dx,OFFSET FLAT:msg_newline
    call puts
.ifdef JITPM
    ret
.endif
    cmp si,OFFSET FLAT:results+64
    jb next_row
    mov dx,OFFSET FLAT:msg_ok
    call puts
    jmp report_exit
/* JITPM and JITWARM must fit an 80-column text display. */
.ifdef JITPM
.equ FIELD,9
.else
.equ FIELD,10
.endif
number:
    pushad
.ifdef JITWARM
    mov di,OFFSET FLAT:decimal_buffer+10
.else
    mov di,OFFSET FLAT:decimal_buffer+FIELD
.endif
    mov byte ptr [di],'$'
    mov ebx,10
1:
    xor edx,edx
    div ebx
    add dl,'0'
    dec di
    mov byte ptr [di],dl
    test eax,eax
    jne 1b
2:
.ifdef JITWARM
    /* Pad to seven digits while reserving room for a full dword. */
    cmp di,OFFSET FLAT:decimal_buffer+3
    jbe 3f
.else
    cmp di,OFFSET FLAT:decimal_buffer
    je 3f
.endif
    dec di
    mov byte ptr [di],' '
    jmp 2b
3:
    mov dx,di
    call puts
    popad
    ret
bench_invalid:
    mov dx,OFFSET FLAT:invalid
    call puts
    mov ax,0x4c01
    int 0x21
heading: .ascii "JITBENCH 1.0   6 warm + 3 x 12 ticks per row\r\nMode xN         S1        S2        S3     Total  Chunks/s\r\n$"
labels: .ascii "RM16 x1 $RM16 x64$PM32 x1 $PM32 x64$"
invalid: .ascii "JITBENCH FAIL: arithmetic, missed tick or empty sample\r\n$"
