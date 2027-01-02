; Runs inside the game: a vectored exception handler that takes a one-shot breakpoint away, notes the moment and lets the thread go on.
; No debugger is needed, so a stop costs microseconds and only the thread that ran into it, and the game lives on when the tool dies.
; The whole block is copied into the game; the data at its end is found relative to the code.
public blob_begin, blob_end, blob_add, blob_remove, blob_data
.code
blob_begin label byte
handler:                                ; rcx = EXCEPTION_POINTERS*
    mov     r8, [rcx]
    mov     r9, [rcx+8]
    cmp     dword ptr [r8], 80000003h
    jne     foreign
    mov     r10, [r8+10h]               ; the place
    lea     r11, blob_data
    push    rbx
    push    rsi
    push    rdi
    xor     eax, eax
    mov     rdx, [r11]                  ; n
    mov     rsi, [r11+8]                ; places, sorted
search:
    cmp     rax, rdx
    jae     missing
    lea     rbx, [rax+rdx]
    shr     rbx, 1
    mov     rdi, [rsi+rbx*8]
    cmp     rdi, r10
    je      found
    jb      lower
    mov     rdx, rbx
    jmp     search
lower:
    lea     rax, [rbx+1]
    jmp     search
missing:                                ; ours from the round before when the original byte is back by now, else a breakpoint of the game itself
    cmp     byte ptr [r10], 0CCh
    jne     resume
    pop     rdi
    pop     rsi
    pop     rbx
foreign:                                ; an error of the game: noted in memory that outlives it (the last ones before the end say why it closed)
    lea     r11, blob_data
    mov     r11, [r11+120]
    test    r11, r11
    jz      pass
    mov     eax, [r8]
    mov     edx, eax
    shr     edx, 28
    cmp     edx, 0Ch
    je      note
    cmp     eax, 80000003h
    jne     pass
note:
    mov     edx, 1
    lock xadd [r11], rdx
    and     edx, 255
    inc     edx
    shl     edx, 7
    add     r11, rdx
    mov     [r11], rax
    mov     rax, [r9+0F8h]              ; rip
    mov     [r11+8], rax
    mov     rax, [r8+20h]               ; 0 read, 1 written, 8 run
    mov     [r11+16], rax
    mov     rax, [r8+28h]               ; the address
    mov     [r11+24], rax
    rdtsc
    shl     rdx, 32
    or      rax, rdx
    mov     [r11+32], rax
    mov     rax, gs:[48h]               ; thread
    mov     [r11+40], rax
    mov     rdx, [r9+98h]               ; rsp
    mov     [r11+48], rdx
    mov     rax, [r9+78h]               ; rax
    mov     [r11+56], rax
    mov     rax, [r9+80h]               ; rcx
    mov     [r11+64], rax
    cmp     dword ptr [r8], 0C0000005h  ; the stack may be read
    jne     pass
    mov     rax, [rdx]
    mov     [r11+72], rax
    mov     rax, [rdx+8]
    mov     [r11+80], rax
pass:
    xor     eax, eax
    ret
found:
    cmp     byte ptr [r10], 0CCh
    jne     resume                      ; another thread was faster
    mov     rdi, [r11+16]               ; original bytes
    mov     dil, [rdi+rbx]
    mov     [r10], dil
    rdtsc
    shl     rdx, 32
    or      rdx, rax
    mov     rdi, [r11+24]               ; moments, -1 = not yet
    mov     rax, -1
    lock cmpxchg [rdi+rbx*8], rdx
    jne     resume
    lock inc qword ptr [r11+32]         ; hits
    mov     rdi, [r11+112]              ; registers wanted?
    test    rdi, rdi
    jz      plain
    mov     rax, rbx
    shl     rax, 7
    add     rdi, rax
    lea     rsi, [r9+78h]               ; rax rcx rdx rbx rsp rbp rsi rdi r8 .. r15
    mov     ecx, 16
    rep     movsq
plain:
    cmp     qword ptr [r11+40], 0       ; collect return addresses?
    je      resume
    mov     rsi, [r9+98h]               ; rsp
    mov     rdi, rsi
    or      rdi, 0FFFh                  ; not beyond this page: the next one may not exist
next:
    lea     rax, [rsi+7]
    cmp     rax, rdi
    ja      resume
    mov     rax, [rsi]
    add     rsi, 8
    cmp     rax, [r11+48]               ; inside the game's code?
    jb      next
    cmp     rax, [r11+56]
    ja      next
    mov     edx, 1
    lock xadd [r11+64], rdx
    cmp     rdx, [r11+72]
    jae     resume
    mov     rcx, [r11+80]
    mov     [rcx+rdx*8], rax
    jmp     next
resume:
    mov     [r9+0F8h], r10              ; rip
    mov     eax, -1
    pop     rdi
    pop     rsi
    pop     rbx
    ret
blob_add label byte                     ; thread start: AddVectoredExceptionHandler(1, handler)
    sub     rsp, 28h
    mov     ecx, 1
    lea     rdx, handler
    lea     rax, blob_data
    call    qword ptr [rax+88]
    lea     rcx, blob_data
    mov     [rcx+104], rax
    xor     eax, eax
    add     rsp, 28h
    ret
blob_remove label byte
    sub     rsp, 28h
    lea     rax, blob_data
    mov     rcx, [rax+104]
    call    qword ptr [rax+96]
    xor     eax, eax
    add     rsp, 28h
    ret
    align 16
blob_data label byte
    dq 16 dup (0)
blob_end label byte
end
