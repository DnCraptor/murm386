org 100h
  cld
  mov si,81h
  call hex
  mov [op],al
  call hex
  mov [mode],al
  mov di,a1
  call arg
  mov di,a2
  call arg
  mov al,[op]
  call phex
  mov al,' '
  call pch
  mov al,[op]
  cmp al,4eh
  je find
  cmp al,8ch
  je screate
  cmp al,6ch
  je create
  cmp al,86h
  je sren
  cmp al,81h
  je sdel
  cmp al,8fh
  je hold
  mov ah,71h
  mov bl,[mode]
  mov cl,bl
  xor ch,ch
  mov dx,a1
  mov si,cx
  mov di,a2
  cmp al,41h
  jne .n41
  mov cx,0027h
.n41:
  cmp al,47h
  jne .n47
  mov dl,0
  mov si,obuf
.n47:
  cmp al,60h
  jne .n60
  mov si,a1
  mov di,obuf
.n60:
  cmp al,43h
  jne .n43
  mov cx,2345h
  cmp bl,1
  jne .n43a
  mov cx,21h
.n43a:
  mov di,3c21h
.n43:
  cmp al,0a0h
  jne .na0
  mov di,obuf
  mov cx,32
.na0:
  int 21h
  call res
  mov al,[op]
  cmp al,43h
  jne .p
  mov ax,[vcx]
  call pw
  mov ax,[vdi]
  call pw
.p:
  mov si,obuf
  call ps
fin:
  call nl
  mov ax,4c00h
  int 21h
create:
  mov ax,716ch
  mov bx,2
  xor cx,cx
  mov dx,12h
  mov si,a1
wr:
  int 21h
  call res
  jc fin
  mov bx,ax
  mov ah,40h
  mov cx,[a1]
  and cx,7ffh
  mov dx,a1
  int 21h
  mov ah,3eh
  int 21h
  jmp fin
screate:
  mov ah,3ch
  xor cx,cx
  mov dx,a1
  jmp wr
sren:
  mov ah,56h
  mov dx,a1
  mov di,a2
  int 21h
  call res
  jmp fin
sdel:
  mov ah,41h
  mov dx,a1
  int 21h
  call res
  jmp fin
hold:            ; rename an open file
  mov ax,716ch
  mov bx,2
  xor cx,cx
  mov dx,1
  mov si,a1
  int 21h
  call res
  mov ax,7156h
  mov dx,a1
  mov di,a2
  int 21h
  call res
  jmp fin
find:
  mov ax,714eh
  mov cl,[mode]
  xor ch,ch
  mov si,1
  mov dx,a1
  mov di,rec
  int 21h
  call res
  jc fin
  mov [h],ax
.l:
  call nl
  mov [vcx],cx
  mov al,' '
  call pch
  mov si,rec+2ch
  call ps
  mov al,'|'
  call pch
  mov si,rec+130h
  call ps
  mov al,' '
  call pch
  mov al,[rec]
  call phex
  mov al,[vcx]
  add al,'0'
  call pch
  mov ax,714fh
  mov bx,[h]
  mov si,1
  mov di,rec
  int 21h
  jnc .l
  call nl
  call res
  mov ax,71a1h
  mov bx,[h]
  int 21h
  call res
  jmp fin
res:             ; print CF AX, keep AX,CF
  mov [vcx],cx
  mov [vdi],di
  pushf
  push ax
  mov al,'-'
  jnc .a
  mov al,'E'
.a:
  call pch
  pop ax
  push ax
  call pw
  pop ax
  popf
  ret
hex:             ; two digits
  lodsb
  cmp al,' '
  je hex
  call dig
  mov ah,al
  lodsb
  call dig
  shl ah,4
  or al,ah
  ret
dig:
  sub al,'0'
  cmp al,10
  jb .r
  and al,0dfh
  sub al,7
.r: ret
arg:
  lodsb
  cmp al,' '
  je arg
  cmp al,13
  je .e
  cmp al,'"'
  je .q
.l: stosb
  lodsb
  cmp al,' '
  je .z
  cmp al,13
  jne .l
.e: dec si
.z: mov al,0
  stosb
  ret
.q: lodsb
  cmp al,'"'
  je .z
  stosb
  jmp .q
phex:
  push ax
  shr al,4
  call .d
  pop ax
  and al,15
.d: add al,'0'
  cmp al,'9'
  jbe pch
  add al,7
pch:
  push ax
  push dx
  mov dl,al
  mov ah,2
  int 21h
  pop dx
  pop ax
  ret
pw:
  push ax
  mov al,ah
  call phex
  pop ax
  call phex
  mov al,' '
  jmp pch
ps: lodsb
  or al,al
  jz .r
  call pch
  jmp ps
.r: ret
nl: mov al,13
  call pch
  mov al,10
  jmp pch
op db 0
mode db 0
h dw 0
vcx dw 0
vdi dw 0
a1 times 300 db 0
a2 times 300 db 0
obuf times 300 db 0
rec times 320 db 0
