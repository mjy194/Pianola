.intel_syntax noprefix
.section .data
pad:
    .byte 0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0   /* 0x13 个 0 */
    .quad 8                                        /* 偏移 0x13: 第 1 轮加载 */
    .quad 1                                        /* 偏移 0x1b: 第 2 轮加载 */
.section .text
.global _start
_start:
    lea rsp, [rip+pad]
    mov rax, 3
1:  mov rcx, [rsp+rax*1+0x10]
    add rax, rcx
    dec rcx
    jne 1b
    mov edi, eax
    mov eax, 60
    syscall
