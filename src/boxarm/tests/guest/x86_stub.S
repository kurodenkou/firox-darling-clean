// x86_64 slice for the universal-binary test. boxarm must never pick it.
    .globl _main
_main:
    movl    $1, %edi
    movl    $0x2000001, %eax        // exit(1)
    syscall
