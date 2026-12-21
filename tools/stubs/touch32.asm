BITS 32
; DWORD WINAPI Touch(Table* t)  stdcall ; t = { u32 count; { u32 addr; u32 len; }[count] }
    push esi
    push edi
    mov ecx, [esp+12]
    mov esi, [ecx]
    lea edi, [ecx+4]
outer:
    test esi, esi
    jz done
    mov edx, [edi]
    mov ecx, [edi+4]
inner:
    test ecx, ecx
    jz next
    mov al, [edx]
    mov [edx], al
    inc edx
    dec ecx
    jmp inner
next:
    add edi, 8
    dec esi
    jmp outer
done:
    pop edi
    pop esi
    xor eax, eax
    ret 4
