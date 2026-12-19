/*
            Copyright Oliver Kowalke 2009.
   Distributed under the Boost Software License, Version 1.0.
      (See accompanying file LICENSE_1_0.txt or copy at
          http://www.boost.org/LICENSE_1_0.txt)
*/

/****************************************************************************************
 *                                                                                      *
 *  ----------------------------------------------------------------------------------  *
 *  |    0    |    1    |    2    |    3    |    4     |    5    |    6    |    7    |  *
 *  ----------------------------------------------------------------------------------  *
 *  |   0x0   |   0x4   |   0x8   |   0xc   |   0x10   |   0x14  |   0x18  |   0x1c  |  *
 *  ----------------------------------------------------------------------------------  *
 *  | fc_mxcsr|fc_x87_cw|  guard  |   EDI   |   ESI    |   EBX   |   EBP   |   EIP   |  *
 *  ----------------------------------------------------------------------------------  *
 *  ----------------------------------------------------------------------------------  *
 *  |    8    |    9    |    10   |    11   |    12    |    13   |    14   |    15   |  *
 *  ----------------------------------------------------------------------------------  *
 *  |   0x20  |   0x24  |   0x28  |                                                  |  *
 *  ----------------------------------------------------------------------------------  *
 *  |  hidden |    to   |   data  |                                                  |  *
 *  ----------------------------------------------------------------------------------  *
 *                                                                                      *
 ****************************************************************************************/

#ifdef __x86_64__
#include "make_x86_64_sysv_elf_gas.S"
#else

/* FreeBSD, OpenBSD and DragonFly return a transfer_t in EAX:EDX instead of through */
/* a hidden pointer, as code compiled with -freg-struct-return does: there is no    */
/* slot `hidden`, `to` is at 0x20 and `data` at 0x24                                */
#if ! defined(BOOST_CONTEXT_I386_REG_STRUCT_RETURN)
# if defined(__FreeBSD__) || defined(__OpenBSD__) || defined(__DragonFly__)
#  define BOOST_CONTEXT_I386_REG_STRUCT_RETURN 1
# else
#  define BOOST_CONTEXT_I386_REG_STRUCT_RETURN 0
# endif
#endif

.file "make_i386_sysv_elf_gas.S"
.text
.globl make_fcontext
.hidden make_fcontext
.align 2
.type make_fcontext,@function
make_fcontext:
    /* first arg of make_fcontext() == top of context-stack */
    movl  0x4(%esp), %eax

    /* reserve space for context-data on context-stack */
    leal  -0x34(%eax), %eax

    /* shift address in EAX to lower 16 byte boundary: the context-function */
    /* and an ontop-function are entered with (ESP + 4) % 16 == 0 */
    andl  $-16, %eax

    /* third arg of make_fcontext() == address of context-function */
    /* stored in EBX */
    movl  0xc(%esp), %ecx
    movl  %ecx, 0x14(%eax)

    /* save MMX control- and status-word */
    stmxcsr (%eax)
    /* save x87 control-word */
    fnstcw  0x4(%eax)

#if defined(BOOST_CONTEXT_TLS_STACK_PROTECTOR)
    /* save stack guard */
    movl  %gs:0x14, %ecx    /* read stack guard from TLS record */
    movl  %ecx, 0x8(%eax)   /* save stack guard */
#endif

#if ! BOOST_CONTEXT_I386_REG_STRUCT_RETURN
    /* address of transport_t returned to this context by jump_fcontext() */
    /* and by an ontop-function, above their stack-pointer */
    leal  0x2c(%eax), %ecx
    movl  %ecx, 0x20(%eax)
#endif

    /* compute abs address of label trampoline */
    call  1f
    /* address of trampoline 1 */
1:  popl  %ecx
    /* compute abs address of label trampoline */
    addl  $trampoline-1b, %ecx
    /* save address of trampoline as return address */
    /* will be entered after calling jump_fcontext() first time */
    movl  %ecx, 0x1c(%eax)

    /* compute abs address of label finish */
    call  2f
    /* address of label 2 */
2:  popl  %ecx
    /* compute abs address of label finish */
    addl  $finish-2b, %ecx
    /* save address of finish as return-address for context-function */
    /* will be entered after context-function returns */
    movl  %ecx, 0x18(%eax)

    ret /* return pointer to context-data */

trampoline:
    /* the transport_t returned by jump_fcontext() or by an ontop-function */
    /* is the argument of the context-function, finish its return-address */
#if BOOST_CONTEXT_I386_REG_STRUCT_RETURN
    /* jump_fcontext() and an ontop-function return it in EAX:EDX */
    movl  %edx, 0x4(%esp)
    movl  %eax, (%esp)
#else
    movl  0x8(%esp), %eax
    movl  0xc(%esp), %ecx
    movl  %ecx, (%esp)
    pushl %eax
#endif
    pushl %ebp
    /* jump to context-function */
    jmp *%ebx

finish:
    call  3f
    /* address of label 3 */
3:  popl  %ebx
    /* compute address of GOT and store it in EBX */
    addl  $_GLOBAL_OFFSET_TABLE_+[.-3b], %ebx

    /* exit code is zero */
    xorl  %eax, %eax
    movl  %eax, (%esp)
    /* exit application */
    call  _exit@PLT
    hlt
.size make_fcontext,.-make_fcontext

/* Mark that we don't need executable stack.  */
.section .note.GNU-stack,"",%progbits

#endif
