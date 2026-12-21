BITS 64
; DWORD WINAPI Touch(Table* t)   rcx = t ; t = { u64 count; { u64 addr; u64 len; }[count] }
; rewrites every byte in place from inside the game, so an emulator (Box64) sees a write to its code
    mov r8, [rcx]
    lea r9, [rcx+8]
outer:
    test r8, r8
    jz done
    mov rdx, [r9]
    mov r10, [r9+8]
inner:
    test r10, r10
    jz next
    mov al, [rdx]
    mov [rdx], al
    inc rdx
    dec r10
    jmp inner
next:
    add r9, 16
    dec r8
    jmp outer
done:
    xor eax, eax
    ret
