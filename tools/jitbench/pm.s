/* JITPM. Keep the JITBENCH 1.0 kernel at its original offsets.
 * Each real-mode configuration change releases the old cache. */
.equ original,results
.equ stage,results+4
.equ wide_counts,results+48

.code32
run_all:
    lea edi,[ebx+wide_counts]
    jmp pm_wide

.code16
bench_rm:
.ifdef JITWARM
    cmp byte ptr [pass_no],0
    jne reuse_cache
.endif
    cmp word ptr [stage],0
    jne configure
    mov ax,0xe300
    int 0x2f
    cmp al,0xff
    jne no_api
    cmp bx,0x4a54
    jne no_api
    mov ax,0xe301
    int 0x2f
    jc no_api
    mov [original],bx
    mov [original+2],cx
.ifdef JITWARM
    call warm_heading
.else
    mov dx,OFFSET FLAT:pm_heading
    call puts
.endif
configure:
    mov si,[stage]
    mov bx,[limits+si]
    mov cx,[limits+si+2]
.ifdef JITAB
    /* E305h releases the cache on every selection, even when the
     * two middle groups use the same mode. */
    movzx di,byte ptr [ab_mode+si]
    mov dx,ab_signature
    mov ax,0xe305
    int 0x2f
    jc ab_refused
    cmp ax,ab_signature
    jne api_failure
.ifdef JITPRE
    mov bx,OFFSET FLAT:pre_roots
1:
    mov si,[bx]
    mov dx,0x5052
    mov ax,0xe306
    int 0x2f
    jc pre_error
    cmp ax,0x5052
    jne pre_error
    add bx,2
    cmp bx,OFFSET FLAT:pre_end
    jb 1b
.endif
.else
    mov ax,0xe302
    int 0x2f
    jc api_failure
.endif
.ifdef JITWARM
reuse_cache:
    inc byte ptr [pass_no]
    mov di,OFFSET FLAT:before
    call snapshot
.endif
    xor eax,eax
    mov [wide_counts],eax
    mov [wide_counts+4],eax
    mov [wide_counts+8],eax
    mov [wide_counts+12],eax
    ret

bench_report:
.ifdef JITWARM
    mov di,OFFSET FLAT:after
    call snapshot
.ifdef JITPRE
    mov dx,0x5052
    mov ax,0xe307
    int 0x2f
    jc pre_error
    cmp ax,0x5052
    jne pre_error
    movzx eax,bx
    mov [after+12],eax
.endif
.endif
    mov ax,0xe301
    int 0x2f
    jc api_failure
    mov di,[stage]
    cmp bx,[limits+di]
    jne api_failure
    cmp cx,[limits+di+2]
    jne api_failure
    test al,1
    jnz api_failure
    /* Print actual KiB separately. A PSRAM allocation can shrink. */
.ifdef JITWARM
.ifdef JITAB
    push si
    mov si,[stage]
    lea dx,[si+ab_label]
    call puts
    pop si
.endif
    movzx eax,si
    call number
    movzx eax,byte ptr [pass_no]
    call number
.else
    movzx eax,bx
    call number
    movzx eax,cx
    call number
    movzx eax,si
    call number
.endif
    test cx,cx
    jz check_off
    test si,si
    jz api_failure
    jmp check_samples
check_off:
    test si,si
    jnz api_failure
check_samples:
    mov si,OFFSET FLAT:wide_counts
    mov cx,4
1:
    cmp dword ptr [si],0
    je invalid_pm
    add si,4
    loop 1b
    mov si,OFFSET FLAT:wide_counts+4
    call print_samples
.ifdef JITWARM
    mov di,[stage]
    cmp word ptr [limits+di+2],0
    je next_cap
.ifdef JITPRE
    cmp byte ptr [pass_no],3
.else
    cmp byte ptr [pass_no],5
.endif
    jb image_start
next_cap:
    mov byte ptr [pass_no],0
.endif
    add word ptr [stage],4
    cmp word ptr [stage],limits_end-limits
    jb image_start
    call restore
    mov dx,OFFSET FLAT:pm_ok
    call puts
    jmp report_exit

restore:
    mov bx,[original]
    mov cx,[original+2]
    mov ax,0xe302
    int 0x2f
    jc restore_error
    mov ax,0xe301
    int 0x2f
    jc restore_error
    cmp bx,[original]
    jne restore_error
    cmp cx,[original+2]
    jne restore_error
    ret
invalid_pm:
    call restore
    jmp bench_invalid
report_abort:
    call restore
    mov dx,OFFSET FLAT:msg_fault
    jmp pm_fail
api_failure:
    call restore
    mov dx,OFFSET FLAT:config_error
    jmp pm_fail
no_api:
    mov dx,OFFSET FLAT:api_error
    jmp pm_fail
restore_error:
    mov dx,OFFSET FLAT:restore_msg
pm_fail:
    call puts
    mov ax,0x4c02
    int 0x21

.ifdef JITWARM
.ifdef JITAB
.ifdef JITPRE
pre_error:
    call restore
    mov dx,OFFSET FLAT:pre_msg
    jmp pm_fail
.ifdef JITCLK
pre_msg: .ascii "JITCLK FAIL: preset unavailable or lost\r\n$"
.elseif ab_signature == 0x5254
pre_msg: .ascii "JITRET FAIL: preset unavailable or lost\r\n$"
.elseif ab_signature == 0x5350
pre_msg: .ascii "JITSP FAIL: preset unavailable or lost\r\n$"
.else
pre_msg: .ascii "JITPRE FAIL: preset unavailable or lost (requires JITPRE firmware)\r\n$"
.endif
.endif
ab_refused:
    cmp word ptr [stage],0
    jne api_failure
ab_unsupported:
    mov dx,OFFSET FLAT:ab_error
    jmp pm_fail
.ifdef JITCLK
ab_error: .ascii "JITCLK requires XLAT_PM32_POLL_AB=ON with CK support\r\n$"
.elseif ab_signature == 0x5254
ab_error: .ascii "JITRET requires XLAT_PM32_POLL_AB=ON with RT support\r\n$"
.elseif ab_signature == 0x5350
ab_error: .ascii "JITSP requires XLAT_PM32_POLL_AB=ON with SP support\r\n$"
.else
ab_error: .ascii "JITAB requires XLAT_PM32_POLL_AB=ON\r\n$"
.endif
.ifdef JITCLK
ab_label: .ascii "A1$ B1$ C1$ C2$ B2$ A2$ "
ab_mode: .long 0,1,2,2,1,0
.else
ab_label: .ascii "A1$ B1$ B2$ A2$ "
ab_mode: .long 0,1,1,0
.endif
limits:
    .rept (limits-ab_mode)/4
    .word 512,384
    .endr
.else
limits: .word 512,384, 512,0, 1280,1024
.endif
.else
limits: .word 512,384, 512,0, 512,64, 1280,1024, 512,384
.endif
limits_end:
.ifndef JITWARM
pm_heading: .ascii "JITPM 1.0  PM32 x64     Arena / cap / actual PM32 in KiB\r\n    Arena      Cap   Actual       S1       S2       S3    Total Chunks/s\r\n$"
.endif
pm_ok: .ascii "OK  JITMEM restored\r\n$"
api_error: .ascii "JITPM requires murm386 JITMEM\r\n$"
config_error: .ascii "JITPM FAIL: PM32 configuration/allocation\r\n$"
restore_msg: .ascii "JITPM FAIL: could not restore JITMEM\r\n$"
