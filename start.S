/* RAM entry: the boot ROM jumps to 0x10000. The cable garbles long runs of equal bytes, so load.py XORs everything past
 * the first 256 bytes with xorshift32 and the loop below undoes it before anything uses it. */
    .section .entry, "ax"
    .global _start
_start:
    psrclr  ie
    lrw     r0, 0x80000100
    mtcr    r0, psr
    lrw     r0, 0x00058000
    mov     sp, r0
    lrw     r1, 0x2545f491          /* seed, same as load.py */
    lrw     r2, 0x00010100
    lrw     r3, __image_end
0:  cmphs   r2, r3
    bt      4f
    lsli    r0, r1, 13
    xor     r1, r0
    lsri    r0, r1, 17
    xor     r1, r0
    lsli    r0, r1, 5
    xor     r1, r0
    ldw     r0, (r2, 0)
    xor     r0, r1
    stw     r0, (r2, 0)
    addi    r2, 4
    br      0b
4:  movi    r0, 0
    lrw     r2, __bss_start
    lrw     r3, __bss_end
1:  cmphs   r2, r3
    bt      2f
    stw     r0, (r2, 0)
    addi    r2, 4
    br      1b
2:  lrw     r0, vectors
    mtcr    r0, vbr                 /* a fault prints where it happened instead of a silent hang */
    jbsr    main
3:  br      3b

    .text
    .balign 1024
vectors:
    .rept 128
    .long fault
    .endr
fault:
    mfcr    a0, epc
    mfcr    a1, psr
    mov     a2, lr
    mov     a3, sp
    lrw     r4, 0x00058000
    mov     sp, r4
    jbsr    hw_fault
5:  br      5b
