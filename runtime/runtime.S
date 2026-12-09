# minicc runtime for RISC-V 64-bit Linux (no libc).
#
#   _start            calls f_main, flushes output, exits with main's return value
#   print_int(int)    decimal output (handles INT_MIN)
#   print_char(int)   one byte
#   print_str(char*)  NUL-terminated string (string literals only)
#
# Output is buffered in a 4 KiB buffer and written with the write(2) syscall.

    .option nopic
    .attribute arch, "rv64im"

    .equ SYS_write, 64
    .equ SYS_exit,  93
    .equ BUFSIZE,   4096

    .bss
    .align 3
out_len: .zero 8
out_buf: .zero BUFSIZE

    .text
    .align 2

    .globl _start
_start:
    .option push
    .option norelax
    la gp, __global_pointer$   # linker relaxation may turn 'la' into gp-relative loads
    .option pop
    call f_main
    mv s1, a0
    call __flush
    mv a0, s1
    li a7, SYS_exit
    ecall

# __flush: write the buffer to stdout. Clobbers a0-a2, a7, t0.
__flush:
    la t0, out_len
    ld a2, 0(t0)
    beqz a2, 1f
    li a0, 1
    la a1, out_buf
    li a7, SYS_write
    ecall
    la t0, out_len
    sd zero, 0(t0)
1:  ret

# __putc(a0 = byte). Clobbers t0-t2 (and a1, a2, a7 when flushing).
__putc:
    la t0, out_len
    ld t1, 0(t0)
    li t2, BUFSIZE
    blt t1, t2, 1f
    addi sp, sp, -16
    sd ra, 8(sp)
    sd a0, 0(sp)
    call __flush
    ld a0, 0(sp)
    ld ra, 8(sp)
    addi sp, sp, 16
    la t0, out_len
    ld t1, 0(t0)
1:  la t2, out_buf
    add t2, t2, t1
    sb a0, 0(t2)
    addi t1, t1, 1
    sd t1, 0(t0)
    ret

    .globl print_char
print_char:
    tail __putc

    .globl print_str
print_str:
    addi sp, sp, -16
    sd ra, 8(sp)
    sd s1, 0(sp)
    mv s1, a0
1:  lbu a0, 0(s1)
    beqz a0, 2f
    call __putc
    addi s1, s1, 1
    j 1b
2:  ld s1, 0(sp)
    ld ra, 8(sp)
    addi sp, sp, 16
    ret

    .globl print_int
print_int:
    addi sp, sp, -48
    sd ra, 40(sp)
    sd s1, 32(sp)
    sd s2, 24(sp)
    sext.w s1, a0
    bgez s1, 1f
    li a0, '-'
    call __putc
    neg s1, s1              # 64-bit negate: safe for INT_MIN
1:  addi s2, sp, 24         # digits are written backwards into sp[0..23]
    li t0, 10
2:  remu t1, s1, t0
    divu s1, s1, t0
    addi t1, t1, '0'
    addi s2, s2, -1
    sb t1, 0(s2)
    bnez s1, 2b
3:  lbu a0, 0(s2)
    call __putc
    addi s2, s2, 1
    addi t2, sp, 24
    blt s2, t2, 3b
    ld s2, 24(sp)
    ld s1, 32(sp)
    ld ra, 40(sp)
    addi sp, sp, 48
    ret
