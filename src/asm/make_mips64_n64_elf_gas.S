/*
            Copyright Jiaxun Yang 2018.
   Distributed under the Boost Software License, Version 1.0.
      (See accompanying file LICENSE_1_0.txt or copy at
          http://www.boost.org/LICENSE_1_0.txt)
*/

/*******************************************************
 *                                                     *
 *  -------------------------------------------------  *
 *  |  0  |  1  |  2  |  3  |  4  |  5  |  6  |  7  |  *
 *  -------------------------------------------------  *
 *  |     0     |     8     |    16     |     24    |  *
 *  -------------------------------------------------  *
 *  |    F24    |    F25    |    F26    |    F27    |  *
 *  -------------------------------------------------  *
 *  -------------------------------------------------  *
 *  |  8  |  9  |  10 |  11 |  12 |  13 |  14 |  15 |  *
 *  -------------------------------------------------  *
 *  |     32    |    40     |     48    |     56    |  *
 *  -------------------------------------------------  *
 *  |    F28    |    F29    |    F30    |    F31    |  *
 *  -------------------------------------------------  *
 *  -------------------------------------------------  *
 *  |  16 |  17 |  18 |  19 |  20 |  21 |  22 |  23 |  *
 *  -------------------------------------------------  *
 *  |     64    |    72     |     80    |     88    |  *
 *  -------------------------------------------------  *
 *  |    S0     |    S1     |     S2    |     S3    |  *
 *  -------------------------------------------------  *
 *  -------------------------------------------------  *
 *  |  24 |  25 |  26 |  27 |  28 |  29 |  30 |  31 |  *
 *  -------------------------------------------------  *
 *  |  96 | 100 | 104 | 108 | 112 | 116 | 120 | 124 |  *
 *  -------------------------------------------------  *
 *  |    S4     |    S5     |     S6    |     S7    |  *
 *  -------------------------------------------------  *
 *  -------------------------------------------------  *
 *  |  32 |  33 |  34 |  35 |  36 |  37 |  38 |  39 |  *
 *  -------------------------------------------------  *
 *  | 128 | 132 | 136 | 140 | 144 | 148 | 152 | 156 |  *
 *  -------------------------------------------------  *
 *  |    FP     |           |     RA    |     PC    |  *
 *  -------------------------------------------------  *
 *  -------------------------                          *
 *  |  40 |  41 |  42 |  43 |                          *
 *  -------------------------                          *
 *  | 160 | 164 | 168 | 172 |                          *
 *  -------------------------                          *
 *  |    GP     |           |                          *
 *  -------------------------                          *
 *                                                     *
 * *****************************************************/

.file "make_mips64_n64_elf_gas.S"
#ifdef __PIC__
/* GCC configured with --with-mips-plt lets the assembler generate non-PIC code here, unlike
   for C++. The absolute reference to _exit then needs a PLT entry, which a program at the
   default address of n64 (0x120000000, no PIE) can not have. */
.abicalls
#endif
.text
.globl make_fcontext
.hidden make_fcontext
.align 3
.type make_fcontext,@function
.ent make_fcontext
make_fcontext:
#ifdef __PIC__
.set    noreorder
.cpload $t9
.set    reorder
#endif
    # shift address in A0 to lower 16 byte boundary
    li $v1, 0xfffffffffffffff0
    and $v0, $v1, $a0

    # reserve space for context-data on context-stack
    #  includes an extra 16 bytes above the stack-pointer the context-function is
    #  entered with; an n64 function does not write above its incoming stack-pointer
    #  when its arguments are passed in registers:
    #  - 8 bytes to save our GP register used in finish
    #  - 8 bytes for alignment
    daddiu $v0, $v0, -176

    # third arg of make_fcontext() == address of context-function
    # stored in S0, the trampoline calls it
    sd  $a2, 64($v0)
    # save global pointer above the context-data
    sd  $gp, 160($v0)

    # compute abs address of label trampoline based on GP
#if defined(__clang__) && defined(__PIC__)
    # not dla: Clang's assembler takes the label, which is defined further down, for an
    # external function and emits R_MIPS_CALL16, on which GNU ld crashes
    ld  $t9, %got_disp(trampoline)($gp)
#else
    dla  $t9, trampoline
#endif

    # jump_fcontext and an ontop-function that returns on this context
    # enter the trampoline: it is the PC and the return-address
    sd  $t9, 144($v0)
    sd  $t9, 152($v0)

    jr  $ra # return pointer to context-data

trampoline:
    # the transfer_t returned by jump_fcontext or by the ontop-function
    # in V0/V1 is the argument of the context-function
    move  $a0, $v0
    move  $a1, $v1
    # call the context-function, finish is its return-address
    move  $t9, $s0
    jalr  $t9

finish:
    # reload our gp register (needed for la)
    ld $gp, 0($sp)

    # call _exit(0)
    #  the previous function should have left the 16 bytes incoming argument
    #  area on the stack which we reuse for calling _exit
    dla $t9, _exit
    move $a0, $zero
    jr $t9
.end make_fcontext
.size make_fcontext, .-make_fcontext

/* Mark that we don't need executable stack.  */
.section .note.GNU-stack,"",%progbits
