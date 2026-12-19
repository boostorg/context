
//          Copyright Oliver Kowalke 2026.
// Distributed under the Boost Software License, Version 1.0.
//    (See accompanying file LICENSE_1_0.txt or copy at
//          http://www.boost.org/LICENSE_1_0.txt)

#ifndef BOOST_CONTEXT_DETAIL_FCONTEXT_I386_SYSV_ELF_INLINE_H
#define BOOST_CONTEXT_DETAIL_FCONTEXT_I386_SYSV_ELF_INLINE_H

// jump_fcontext() and ontop_fcontext() as GNU inline assembly (i386, SysV, ELF).
// Selected with BOOST_USE_INLINE_ASM (b2: context-impl=inline-asm,
// CMake: BOOST_CONTEXT_IMPLEMENTATION=inline-asm); make_fcontext() stays in the library
// (src/fcontext.cpp) and shares the context-data layout defined here.
//
// The switch is an asm statement in the caller instead of a call into src/asm/*.S.
// eax, ecx, esi and edi carry the switch contract; every other register but esp and ebp
// is declared clobbered (the resumed context may have changed all of them), so the
// compiler spills exactly what is live at the call site. The asm itself only saves ebp,
// the FP control words and (optionally) the TLS stack guard.
//
// Context-data. A fcontext_t addresses its lowest byte. It is placed
// BOOST_CONTEXT_INLINE_FRAME_SIZE bytes below the stack-pointer E the suspended context had
// at its asm statement:
//
//    0x00  mxcsr                  (skipped with BOOST_USE_TSX)
//    0x04  x87 control-word       (skipped with BOOST_USE_TSX)
//    0x08  TLS stack guard        (only with BOOST_CONTEXT_TLS_STACK_PROTECTOR)
//    0x0c  ebp
//    0x10  resume address         (the `1:` label of the suspending asm statement)
//
// A suspended context is entered with eax = fctx of the context that left, esi = its `vp`,
// ecx = its `fn` (0 for jump_fcontext), ebp restored and esp == E. Every asm statement has
// this very register contract at its resume label, so a context suspended in one statement
// is resumable from any other.
//
// ontop_fcontext() resumes like jump_fcontext() and passes `fn` along in ecx. The resumed
// context calls `fn` itself directly behind its asm statement and returns the result in
// place of the transfer_t it was resumed with. `fn` thus runs on the target stack as an
// ordinary call from compiler generated code: an exception it throws (resume_with(),
// forced_unwind of ~fiber()) unwinds through the call frames of the target, and the asm
// statements need no unwind information. A debugger or profiler that interrupts the
// context inside the few instructions of the asm statement can not unwind it.

#include <boost/config.hpp>

// needs transfer_t, which fcontext.hpp defines before it includes this header
#if ! defined(BOOST_CONTEXT_DETAIL_FCONTEXT_H)
# error "include <boost/context/detail/fcontext.hpp> instead"
#endif

#if ! defined(__i386__) || ! defined(__ELF__) || \
    ! ( defined(__GNUC__) || defined(__clang__) )
# error "BOOST_USE_INLINE_ASM: only i386 SysV ELF with GCC/Clang"
#endif

#if defined(__clang__)
# if __clang_major__ < 12
#  error "BOOST_USE_INLINE_ASM requires Clang >= 12"
# endif
#elif __GNUC__ < 10
# error "BOOST_USE_INLINE_ASM requires GCC >= 10"
#endif

// The switch does not maintain the shadow stack of CET. -fcf-protection=return and =full
// mark the object as shadow stack compatible, so the loader may enable the shadow stack and
// the first return across a switch would fault. -fcf-protection=branch (IBT) is supported.
#if defined(__CET__) && ( __CET__ & 2)
# error "BOOST_USE_INLINE_ASM does not support the CET shadow stack; compile with -fcf-protection=branch or use context-impl=fcontext"
#endif

// bytes between the stack-pointer of a suspended context and its context-data
#define BOOST_CONTEXT_INLINE_FRAME_SIZE 0x20

#define BOOST_CONTEXT_INLINE_FRAME BOOST_STRINGIZE( BOOST_CONTEXT_INLINE_FRAME_SIZE)

// indirect jump target with IBT
#if defined(__CET__) && ( __CET__ & 1)
# define BOOST_CONTEXT_INLINE_ENDBR "endbr32\n\t"
#else
# define BOOST_CONTEXT_INLINE_ENDBR
#endif

// After AVX code that the compiler did not end with vzeroupper (it emits one before
// calls, not before asm statements) the upper halves of the YMM registers are dirty, and
// the legacy SSE stmxcsr/ldmxcsr below as well as SSE code of the resumed context pay the
// AVX-SSE transition penalty. All vector registers are clobbered, zeroing their upper
// halves loses nothing. vzeroupper aborts an RTM transaction, though, and with
// BOOST_USE_TSX a switch must not abort the transaction it runs in: the switch leaves the
// upper halves alone then, as the separately assembled functions always do.
#if defined(__AVX__) && ! defined(BOOST_USE_TSX)
# define BOOST_CONTEXT_INLINE_VZEROUPPER "vzeroupper\n\t"
#else
# define BOOST_CONTEXT_INLINE_VZEROUPPER
#endif

// MXCSR and x87 control-word. Loading them is expensive, and the contexts of a thread
// usually share both values: the switch loads each value of the target only if it differs
// from the one just saved for the suspended context (eax). Of MXCSR only the control bits
// 6-15 count: the exception flags 0-5 are sticky and caller-saved, so contexts often
// differ in them alone. As after a call, the resumed context gets the flags of the
// suspended one; where the control bits differ, the switch loads them together with these
// flags. The loads sit behind the jmp of the switch
// (BOOST_CONTEXT_INLINE_RESTORE_FPU_COLD), so that no branch is taken where the values
// match.
#if ! defined(BOOST_USE_TSX)
# define BOOST_CONTEXT_INLINE_SAVE_FPU \
    "stmxcsr  (%%esp)\n\t" \
    "fnstcw   0x4(%%esp)\n\t"
# define BOOST_CONTEXT_INLINE_RESTORE_FPU \
    "movl     (%%eax), %%edx\n\t" \
    "xorl     (%%esp), %%edx\n\t" \
    "testl    $0xffc0, %%edx\n\t" \
    "jne      3f\n" \
    "4:\n\t" \
    "movzwl   0x4(%%esp), %%edx\n\t" \
    "cmpw     %%dx, 0x4(%%eax)\n\t" \
    "jne      5f\n" \
    "6:\n\t"
# define BOOST_CONTEXT_INLINE_RESTORE_FPU_COLD \
    "3:\n\t" \
    "andl     $0x3f, %%edx\n\t" \
    "je       7f\n\t" \
    "xorl     %%edx, (%%esp)\n" \
    "7:\n\t" \
    "ldmxcsr  (%%esp)\n\t" \
    "jmp      4b\n" \
    "5:\n\t" \
    "fldcw    0x4(%%esp)\n\t" \
    "jmp      6b\n"
#else
# define BOOST_CONTEXT_INLINE_SAVE_FPU
# define BOOST_CONTEXT_INLINE_RESTORE_FPU
# define BOOST_CONTEXT_INLINE_RESTORE_FPU_COLD
#endif

// stack guard in the TLS record
#if defined(BOOST_CONTEXT_TLS_STACK_PROTECTOR)
# define BOOST_CONTEXT_INLINE_SAVE_GUARD \
    "movl  %%gs:0x14, %%edx\n\t" \
    "movl  %%edx, 0x8(%%esp)\n\t"
# define BOOST_CONTEXT_INLINE_RESTORE_GUARD \
    "movl  0x8(%%esp), %%edx\n\t" \
    "movl  %%edx, %%gs:0x14\n\t"
#else
# define BOOST_CONTEXT_INLINE_SAVE_GUARD
# define BOOST_CONTEXT_INLINE_RESTORE_GUARD
#endif

// Everything the SysV ABI treats as caller-saved plus the callee-saved registers that are
// not preserved by the switch. eax, edi, esi and ecx are operands, esp and ebp are
// restored by the asm. An asm statement is no call: nothing is implied clobbered.
//
// Registers of ISA extensions (SSE xmm0-xmm7, MMX) are clobbered whenever the compiler may
// allocate them. GCC rejects a clobber of a register that the flags of the translation
// unit do not enable, so it gets them only if the whole translation unit enables the
// extension. Clang accepts them regardless and lists them unconditionally, which also
// covers functions whose target attribute enables an extension. With GCC such a function
// must not inline the switch.
//
// GCC records a clobber of xmm0-xmm7 in the widest mode of the register, 256 bit with AVX
// (512 bit with AVX-512), so that the upper halves of the YMM registers are dirty for it
// behind the asm statement: from -O2 on it inserts a vzeroupper before the next call or
// return, which would abort the RTM transaction that a switch with BOOST_USE_TSX may run
// in. As 128 bit outputs of the asm statement these registers are just as dead behind it,
// and GCC inserts nothing.
#if defined(BOOST_USE_TSX) && defined(__AVX__) && ! defined(__clang__)
# define BOOST_CONTEXT_INLINE_CLOBBERS_SSE
# define BOOST_CONTEXT_INLINE_XMM_REGISTERS \
    typedef float boost_context_xmm __attribute__(( vector_size( 16) )); \
    register boost_context_xmm xmm0 __asm__( "xmm0"), xmm1 __asm__( "xmm1"), \
        xmm2 __asm__( "xmm2"), xmm3 __asm__( "xmm3"), xmm4 __asm__( "xmm4"), \
        xmm5 __asm__( "xmm5"), xmm6 __asm__( "xmm6"), xmm7 __asm__( "xmm7");
# define BOOST_CONTEXT_INLINE_XMM_OUTPUTS \
    , "=x"( xmm0), "=x"( xmm1), "=x"( xmm2), "=x"( xmm3), "=x"( xmm4), "=x"( xmm5), \
      "=x"( xmm6), "=x"( xmm7)
#elif defined(__SSE__) || defined(__clang__)
# define BOOST_CONTEXT_INLINE_CLOBBERS_SSE \
    , "xmm0", "xmm1", "xmm2", "xmm3", "xmm4", "xmm5", "xmm6", "xmm7"
# define BOOST_CONTEXT_INLINE_XMM_REGISTERS
# define BOOST_CONTEXT_INLINE_XMM_OUTPUTS
#else
# define BOOST_CONTEXT_INLINE_CLOBBERS_SSE
# define BOOST_CONTEXT_INLINE_XMM_REGISTERS
# define BOOST_CONTEXT_INLINE_XMM_OUTPUTS
#endif

// x87 and MMX registers share the physical register stack
#if defined(__MMX__) || defined(__clang__)
# define BOOST_CONTEXT_INLINE_CLOBBERS_MMX \
    , "mm0", "mm1", "mm2", "mm3", "mm4", "mm5", "mm6", "mm7"
#else
# define BOOST_CONTEXT_INLINE_CLOBBERS_MMX
#endif

#define BOOST_CONTEXT_INLINE_CLOBBERS \
    "ebx", "edx" \
    BOOST_CONTEXT_INLINE_CLOBBERS_SSE \
    , "st", "st(1)", "st(2)", "st(3)", "st(4)", "st(5)", "st(6)", "st(7)" \
    BOOST_CONTEXT_INLINE_CLOBBERS_MMX \
    , "memory", "cc"

namespace boost {
namespace context {
namespace detail {

// Suspends the current context, resumes `to` and returns the fctx of the suspended
// context. `vp` and `fn` are updated to the values the resuming context passes.
BOOST_FORCEINLINE
void * inline_switch( fcontext_t const to, void * & vp, transfer_t (* & fn)( transfer_t) ) {
    void * target = to;
    void * fctx;
    BOOST_CONTEXT_INLINE_XMM_REGISTERS
    __asm__ __volatile__(
        BOOST_CONTEXT_INLINE_VZEROUPPER
        // context-data below the stack-pointer of the current context
        "leal  -" BOOST_CONTEXT_INLINE_FRAME "(%%esp), %%esp\n\t"
        "call  2f\n\t"
        "2:\n\t"
        "popl  %%edx\n\t"
        "addl  $1f-2b, %%edx\n\t"
        "movl  %%edx, 0x10(%%esp)\n\t"
        BOOST_CONTEXT_INLINE_SAVE_FPU
        BOOST_CONTEXT_INLINE_SAVE_GUARD
        "movl  %%ebp, 0xc(%%esp)\n\t"
        // fcontext_t of the suspended context
        "movl  %%esp, %%eax\n\t"
        // switch to the target
        "movl  %%edi, %%esp\n\t"
        BOOST_CONTEXT_INLINE_RESTORE_FPU
        BOOST_CONTEXT_INLINE_RESTORE_GUARD
        "movl  0xc(%%esp), %%ebp\n\t"
        "movl  0x10(%%esp), %%edx\n\t"
        "leal  " BOOST_CONTEXT_INLINE_FRAME "(%%esp), %%esp\n\t"
        "jmp   *%%edx\n"
        // loads of MXCSR and of the x87 control-word, reached only where they differ
        BOOST_CONTEXT_INLINE_RESTORE_FPU_COLD
        "1:\n\t"
        BOOST_CONTEXT_INLINE_ENDBR
        : "=a"( fctx), "+D"( target), "+S"( vp), "+c"( fn) BOOST_CONTEXT_INLINE_XMM_OUTPUTS
        :
        : BOOST_CONTEXT_INLINE_CLOBBERS);
    return fctx;
}

}}}

#undef BOOST_CONTEXT_INLINE_FRAME
#undef BOOST_CONTEXT_INLINE_ENDBR
#undef BOOST_CONTEXT_INLINE_VZEROUPPER
#undef BOOST_CONTEXT_INLINE_SAVE_FPU
#undef BOOST_CONTEXT_INLINE_RESTORE_FPU
#undef BOOST_CONTEXT_INLINE_RESTORE_FPU_COLD
#undef BOOST_CONTEXT_INLINE_SAVE_GUARD
#undef BOOST_CONTEXT_INLINE_RESTORE_GUARD
#undef BOOST_CONTEXT_INLINE_CLOBBERS_SSE
#undef BOOST_CONTEXT_INLINE_XMM_REGISTERS
#undef BOOST_CONTEXT_INLINE_XMM_OUTPUTS
#undef BOOST_CONTEXT_INLINE_CLOBBERS_MMX
#undef BOOST_CONTEXT_INLINE_CLOBBERS

#endif // BOOST_CONTEXT_DETAIL_FCONTEXT_I386_SYSV_ELF_INLINE_H
