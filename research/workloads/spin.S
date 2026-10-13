.intel_syntax noprefix
.global _start
.text
_start:
    mov rcx, 100000000        /* 1 亿次循环 */
1:  add rax, 3
    or  rbx, 2
    add rcx, -1
    jne 1b
    mov edi, eax
    mov eax, 60
    syscall
