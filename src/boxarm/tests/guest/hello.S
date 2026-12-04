// Milestone 1 smoke test: no C, no stack, just two Darwin syscalls.
    .data
msg:
    .ascii  "Hello, boxARM!\n"
msg_end:
    .set    msg_len, msg_end - msg

    .text
    .globl _main
    .p2align 2
_main:
    mov     x0, #1                  // fd = stdout
    adrp    x1, msg@PAGE
    add     x1, x1, msg@PAGEOFF
    mov     x2, #msg_len
    mov     x16, #4                 // SYS_write
    svc     #0x80
    mov     x0, #0
    mov     x16, #1                 // SYS_exit
    svc     #0x80
    brk     #1                      // unreachable
