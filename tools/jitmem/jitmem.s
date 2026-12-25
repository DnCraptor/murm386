# JITMEM.COM: run-time JIT memory sizes (INT 2Fh AH=E3h, see README.md).
#   JITMEM                      show the sizes
#   JITMEM <arena> [<pm32>]     set them, KiB (pm32 omitted: unchanged)
#   JITMEM OFF                  no JIT memory (all of it back to XMS)
#   JITMEM DEFAULT              the firmware build defaults
# Exit code: 0 done, 1 bad arguments or out of range, 2 no JIT control.
        .intel_syntax noprefix
        .code16
        .text
        .globl _start
_start:
        mov     ax, 0xE300
        int     0x2F
        cmp     al, 0xFF
        jne     no_api
        cmp     bx, 0x4A54
        jne     no_api

        mov     si, 0x81
        call    skip_spaces
        mov     al, [si]
        cmp     al, 0x0D
        je      show
        cmp     al, '/'
        je      usage
        cmp     al, '?'
        je      usage
        or      al, 0x20
        cmp     al, 'o'
        je      set_off
        cmp     al, 'd'
        je      set_default
        call    number
        jc      usage
        mov     [arena], ax
        call    skip_spaces
        cmp     byte ptr [si], 0x0D
        jne     second
        mov     ax, 0xE301          # keep the PM32 cap
        int     0x2F
        mov     [pm32], cx
        jmp     do_set
second:
        call    number
        jc      usage
        mov     [pm32], ax
        call    skip_spaces
        cmp     byte ptr [si], 0x0D
        jne     usage
do_set:
        mov     bx, [arena]
        mov     cx, [pm32]
        mov     ax, 0xE302
        int     0x2F
        jc      out_of_range
        jmp     show
set_off:                            # the same as 0: PM32 needs the arena
        mov     ax, 0xE301
        int     0x2F
        xor     bx, bx
        mov     ax, 0xE302
        int     0x2F
        jmp     show
set_default:
        mov     ax, 0xE303
        int     0x2F

show:
        mov     ax, 0xE301
        int     0x2F
        mov     [arena], bx
        mov     [pm32], cx
        mov     [arena_now], dx
        mov     [pm32_now], si
        mov     [largest], di
        mov     [pending], al
        mov     ax, 0xE30C          # CF: older firmware
        xor     dx, dx
        xor     di, di
        int     0x2F
        jc      show_sizes
        mov     [all_now], bx
        mov     [of_xms], si
        mov     [xms_known], di
        mov     [mode], cx
        cmp     word ptr [arena], 0
        jne     1f
        mov     dx, offset msg_off
        call    puts
        jmp     show_all
1:      cmp     dx, 0x5452          # without the traces: the arena in any mode
        jne     show_sizes
        mov     dx, offset msg_mode1
        cmp     word ptr [mode], 1
        jb      show_sizes
        je      2f
        mov     dx, offset msg_mode2
2:      call    puts
show_all:
        mov     dx, offset msg_all
        call    puts
        mov     ax, [all_now]
        call    putu
        cmp     word ptr [xms_known], 0x4D58
        jne     show_free
        mov     dx, offset msg_xms
        call    puts
        mov     ax, [of_xms]
        call    putu
        jmp     show_free
show_sizes:
        mov     dx, offset msg_cfg
        call    puts
        mov     ax, [arena]
        call    putu
        mov     dx, offset msg_pm32
        call    puts
        mov     ax, [pm32]
        call    putu
        mov     dx, offset msg_now
        call    puts
        mov     ax, [arena_now]
        call    putu
        mov     dx, offset msg_pm32
        call    puts
        mov     ax, [pm32_now]
        call    putu
show_free:
        mov     dx, offset msg_free
        call    puts
        mov     ax, [largest]
        call    putu
        mov     dx, offset msg_crlf
        call    puts
        test    byte ptr [pending], 1
        jz      done
        mov     dx, offset msg_pending
        call    puts
done:
        mov     ax, 0x4C00
        int     0x21

usage:
        mov     dx, offset msg_usage
        call    puts
        mov     ax, 0x4C01
        int     0x21
out_of_range:
        mov     dx, offset msg_range
        call    puts
        mov     ax, 0x4C01
        int     0x21
no_api:
        mov     dx, offset msg_no_api
        call    puts
        mov     ax, 0x4C02
        int     0x21

# SI -> first character that is not a space or a tab
skip_spaces:
        cmp     byte ptr [si], ' '
        je      1f
        cmp     byte ptr [si], 9
        jne     2f
1:      inc     si
        jmp     skip_spaces
2:      ret

# Decimal at SI, followed by a space, tab or CR: AX, CF=0; else CF=1.
number:
        xor     ax, ax
        xor     cx, cx              # digits
1:      mov     bl, [si]
        sub     bl, '0'
        cmp     bl, 9
        ja      2f
        mov     dx, 10
        mul     dx
        jc      3f
        add     al, bl
        adc     ah, 0
        jc      3f
        inc     si
        inc     cx
        jmp     1b
2:      jcxz    3f
        mov     bl, [si]
        cmp     bl, ' '
        je      4f
        cmp     bl, 9
        je      4f
        cmp     bl, 0x0D
        je      4f
3:      stc
        ret
4:      clc
        ret

puts:                               # DX = '$'-terminated
        mov     ah, 9
        int     0x21
        ret

putu:                               # AX unsigned decimal
        mov     bx, 10
        xor     cx, cx
1:      xor     dx, dx
        div     bx
        push    dx
        inc     cx
        test    ax, ax
        jnz     1b
2:      pop     dx
        add     dl, '0'
        mov     ah, 2
        int     0x21
        loop    2b
        ret

msg_off:     .ascii "JIT is off (JITMEM 0): interpreter only, in any JITMODE\r\n$"
msg_mode1:   .ascii "JITMODE 1: interpreter only, needs no JIT memory\r\n$"
msg_mode2:   .ascii "JITMODE 2: traces, a fixed size (JITMEM sizes are for JITMODE 0)\r\n$"
msg_all:     .ascii "allocated now, KiB: $"
msg_xms:     .ascii ", taken from XMS: $"
msg_cfg:     .ascii "JIT memory, KiB: arena $"
msg_pm32:    .ascii ", PM32 $"
msg_now:     .ascii "\r\nallocated now:   arena $"
msg_free:    .ascii "\r\nlargest free block of the native PSRAM pool: $"
msg_crlf:    .ascii "\r\n$"
msg_pending: .ascii "release deferred to the end of the current native call\r\n$"
msg_usage:   .ascii "JITMEM [arena [pm32]] | OFF | DEFAULT\r\n"
             .ascii "  OFF, 0 no JIT memory: interpreter only\r\n"
             .ascii "  arena  JIT memory, KiB: 64..8192 (PM32 is loaned from it).\r\n"
             .ascii "         JITMODE 2 takes a fixed size instead, with any arena but 0\r\n"
             .ascii "  pm32   cap of the PM32 part, KiB: 0 (PM32 off) .. 1024\r\n"
             .ascii "The memory returns to the pool (XMS) at once; the next program\r\n"
             .ascii "allocates the new sizes.\r\n$"
msg_range:   .ascii "Out of range: arena 0 or 64..8192, pm32 0..1024 (KiB)\r\n$"
msg_no_api:  .ascii "No JIT memory control (INT 2Fh AX=E300h): firmware without XLAT?\r\n$"

arena:      .word 0
pm32:       .word 0
arena_now:  .word 0
pm32_now:   .word 0
largest:    .word 0
all_now:    .word 0
of_xms:     .word 0
xms_known:  .word 0
mode:       .word 0
pending:    .byte 0
