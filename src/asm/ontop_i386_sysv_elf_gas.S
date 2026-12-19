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
#include "ontop_x86_64_sysv_elf_gas.S"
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

.file "ontop_i386_sysv_elf_gas.S"
.text
.globl ontop_fcontext
.hidden ontop_fcontext
.align 2
.type ontop_fcontext,@function
ontop_fcontext:
    leal  -0x1c(%esp), %esp  /* prepare stack */

#if !defined(BOOST_USE_TSX)
    stmxcsr  (%esp)     /* save MMX control- and status-word */
    fnstcw   0x4(%esp)  /* save x87 control-word */
#endif

#if defined(BOOST_CONTEXT_TLS_STACK_PROTECTOR)
    movl  %gs:0x14, %ecx    /* read stack guard from TLS record */
    movl  %ecx, 0x8(%esp)   /* save stack guard */
#endif

    movl  %edi, 0xc(%esp)  /* save EDI */
    movl  %esi, 0x10(%esp)  /* save ESI */
    movl  %ebx, 0x14(%esp)  /* save EBX */
    movl  %ebp, 0x18(%esp)  /* save EBP */

    /* store ESP (pointing to context-data) in ECX */
    movl  %esp, %ecx

#if BOOST_CONTEXT_I386_REG_STRUCT_RETURN
    /* first arg of ontop_fcontext() == fcontext to jump to */
    movl  0x20(%esp), %eax

    /* pass parent fcontext_t */
    movl  %ecx, 0x20(%eax)

    /* second arg of ontop_fcontext() == data to be transferred */
    movl  0x24(%esp), %ecx

    /* pass data */
    movl %ecx, 0x24(%eax)

    /* third arg of ontop_fcontext() == ontop-function */
    movl  0x28(%esp), %ecx

    /* restore ESP (pointing to context-data) from EAX */
    movl  %eax, %esp

    /* the ontop-function returns its transfer_t in EAX:EDX to the resumed context */
#else
    /* first arg of ontop_fcontext() == fcontext to jump to */
    movl  0x24(%esp), %eax

    /* pass parent fcontext_t */
    movl  %ecx, 0x24(%eax)

    /* second arg of ontop_fcontext() == data to be transferred */
    movl  0x28(%esp), %ecx

    /* pass data */
    movl %ecx, 0x28(%eax)

    /* third arg of ontop_fcontext() == ontop-function */
    movl  0x2c(%esp), %ecx

    /* restore ESP (pointing to context-data) from EAX */
    movl  %eax, %esp

    /* address of returned transport_t */
    movl 0x20(%esp), %eax
    /* return parent fcontext_t */
    movl  %ecx, (%eax)
    /* return data */
    movl %edx, 0x4(%eax)
#endif

#if !defined(BOOST_USE_TSX)
    ldmxcsr  (%esp)     /* restore MMX control- and status-word */
    fldcw    0x4(%esp)  /* restore x87 control-word */
#endif

#if defined(BOOST_CONTEXT_TLS_STACK_PROTECTOR)
    movl  0x8(%esp), %edx  /* load stack guard */
    movl  %edx, %gs:0x14   /* restore stack guard to TLS record */
#endif

    movl  0xc(%esp), %edi  /* restore EDI */
    movl  0x10(%esp), %esi  /* restore ESI */
    movl  0x14(%esp), %ebx  /* restore EBX */
    movl  0x18(%esp), %ebp  /* restore EBP */

    leal  0x1c(%esp), %esp  /* prepare stack */

    /* jump to context */
    jmp *%ecx
.size ontop_fcontext,.-ontop_fcontext

/* Mark that we don't need executable stack.  */
.section .note.GNU-stack,"",%progbits

#endif
