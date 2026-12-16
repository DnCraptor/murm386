/* JITWARM uses the same image layout through pm_wide as JITPM.
 * E304h is optional. Sample in real mode only, outside the benchmark. */
.equ pass_no,results+6
.equ stats,results+7
.equ before,results+8
.equ after,results+28
.code16
warm_heading:
.ifdef JITAB
    mov dx,OFFSET FLAT:ab_title
    call puts
    mov ax,cs
    movzx eax,ax
    call number
.endif
    mov dx,OFFSET FLAT:warm_title
    call puts
    xor bx,bx
    mov ax,0xe304
    int 0x2f
.ifdef JITAB
    jc ab_unsupported
.else
    jc 1f
.endif
    mov byte ptr [stats],1
    mov dx,OFFSET FLAT:stat_labels
    call puts
1:
    mov dx,OFFSET FLAT:msg_newline
    jmp puts

snapshot:
    cmp byte ptr [stats],0
    je 2f
    xor bx,bx
1:
    mov ax,0xe304
    int 0x2f
    jc api_failure
    mov [di],ax
    mov [di+2],dx
    add di,4
    inc bx
    cmp bx,5
    jb 1b
2:
    ret

warm_stats:
    cmp byte ptr [stats],0
    je 2f
    /* EBP is the sum of S1..S3. Counters include all six warm ticks. */
    add ebp,[wide_counts]
    xor si,si
1:
    mov eax,[after+si]
    sub eax,[before+si]
    call number
    add si,4
    cmp si,12
    jb 1b
    mov eax,[after+12]
.ifndef JITPRE
    sub eax,[before+12]
    xor edx,edx
    mov ecx,1000
    div ecx
.endif
    call number
    mov eax,[after+16]
    sub eax,[before+16]
    xor edx,edx
    div ebp
    call number
2:
    ret

.ifdef JITAB
.ifdef JITCLK
ab_title: .ascii "JITCLK 1.0 PM32 x64  A=full B=budget C=budget+IRQ  CS (decimal)$"
.elseif ab_signature == 0x5254
ab_title: .ascii "JITRET 1.0 PM32 x64  A=full poll  B=short tail  CS (decimal)$"
.elseif ab_signature == 0x5350
ab_title: .ascii "JITSP 1.0  PM32 x64   A=old ESP  B=paired ESP  CS (decimal)$"
.else
.ifdef JITPRE
ab_title: .ascii "JITPRE 1.0 PM32 x64   A=LDR+LDR  B=LDRD   CS (decimal)$"
.else
ab_title: .ascii "JITAB 1.0  PM32 x64   A=LDR+LDR  B=LDRD   CS (decimal)$"
.endif
.endif
warm_title: .ascii "\r\nID    KiB   Pass     S1     S2     S3     /s$"
.else
warm_title: .ascii "JITWARM 1.1  PM32 x64   6 warm + 3 x 12 ticks per pass\r\n    KiB   Pass     S1     S2     S3     /s$"
.endif
.ifdef JITPRE
stat_labels: .ascii "    New  Evict    Inv    Pre Nat/ch$"
.else
stat_labels: .ascii "    New  Evict    Inv CompMS Nat/ch$"
.endif
