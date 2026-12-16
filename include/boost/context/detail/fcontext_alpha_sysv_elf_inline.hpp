
//          Copyright 2026.
// Distributed under the Boost Software License, Version 1.0.
//    (See accompanying file LICENSE_1_0.txt or copy at
//          http://www.boost.org/LICENSE_1_0.txt)

#ifndef BOOST_CONTEXT_DETAIL_FCONTEXT_ALPHA_SYSV_ELF_INLINE_H
#define BOOST_CONTEXT_DETAIL_FCONTEXT_ALPHA_SYSV_ELF_INLINE_H

// jump_fcontext() and ontop_fcontext() as GNU inline assembly (alpha, SysV, ELF).
// Selected with BOOST_USE_INLINE_ASM (b2: context-impl=inline-asm,
// CMake: BOOST_CONTEXT_IMPLEMENTATION=inline-asm); make_fcontext() stays in the library
// (src/fcontext.cpp) and shares the context-data layout defined here.
//
// The switch is an asm statement in the caller instead of a call into src/asm/*.S.
// $16, $17 and $18 carry the switch contract; $15 and $29 are saved and restored
// explicitly; every other register except $30, $31 and the FP zero register $f31 is
// declared clobbered (the resumed context may have changed all of them), so the compiler
// spills exactly what is live at the call site.
//
// Context-data. A fcontext_t addresses its lowest byte. It is placed
// BOOST_CONTEXT_INLINE_FRAME_SIZE bytes below the stack-pointer E the suspended context had
// at its asm statement:
//
//    0x00  $15 (frame pointer)
//    0x08  $29 (global pointer)
//    0x10  resume address         (the `1:` label of the suspending asm statement)
//
// A suspended context is entered with $16 = fctx of the context that left, $17 = its `vp`,
// $18 = its `fn` (0 for jump_fcontext), $15 and $29 restored and $30 == E. Every asm
// statement has this very register contract at its resume label, so a context suspended
// in one statement is resumable from any other.
//
// ontop_fcontext() resumes like jump_fcontext() and passes `fn` along in $18. The resumed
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

#if ! defined(__alpha__) || ! defined(__ELF__) || ! defined(__GNUC__) || defined(__clang__)
# error "BOOST_USE_INLINE_ASM: only alpha SysV ELF with GCC"
#endif

#if __GNUC__ < 10
# error "BOOST_USE_INLINE_ASM requires GCC >= 10"
#endif

// bytes between the stack-pointer of a suspended context and its context-data
#define BOOST_CONTEXT_INLINE_FRAME_SIZE 32

#define BOOST_CONTEXT_INLINE_FRAME BOOST_STRINGIZE( BOOST_CONTEXT_INLINE_FRAME_SIZE)

// Everything the SysV ABI treats as caller-saved plus the callee-saved registers that are
// not preserved by the switch. $16, $17 and $18 are operands, $30 is restored by the asm,
// $15 and $29 are saved and restored by the asm. $31 is the zero register. An asm
// statement is no call: nothing is implied clobbered.
#define BOOST_CONTEXT_INLINE_CLOBBERS \
    "$0", "$1", "$2", "$3", "$4", "$5", "$6", "$7", \
    "$8", "$9", "$10", "$11", "$12", "$13", "$14", \
    "$19", "$20", "$21", "$22", "$23", "$24", "$25", "$26", "$27", "$28", \
    "$f0", "$f1", "$f2", "$f3", "$f4", "$f5", "$f6", "$f7", \
    "$f8", "$f9", "$f10", "$f11", "$f12", "$f13", "$f14", "$f15", \
    "$f16", "$f17", "$f18", "$f19", "$f20", "$f21", "$f22", "$f23", \
    "$f24", "$f25", "$f26", "$f27", "$f28", "$f29", "$f30", \
    "memory"

namespace boost {
namespace context {
namespace detail {

// Suspends the current context, resumes `to` and returns the fctx of the suspended
// context. `vp` and `fn` are updated to the values the resuming context passes.
BOOST_FORCEINLINE
void * inline_switch( fcontext_t const to, void * & vp, transfer_t (* & fn)( transfer_t) ) {
    register void * fctx __asm__("$16") = to;
    register void * vp_reg __asm__("$17") = vp;
    register transfer_t (* fn_reg)( transfer_t) __asm__("$18") = fn;
    __asm__ __volatile__(
        // context-data below the stack-pointer of the current context
        "lda   $30, -" BOOST_CONTEXT_INLINE_FRAME "($30)\n\t"
        // resume address of the suspended context
        "br    $1, 2f\n\t"
        "2:\n\t"
        "lda   $1, 1f-2b($1)\n\t"
        "stq   $1, 0x10($30)\n\t"
        "stq   $15, 0($30)\n\t"
        "stq   $29, 8($30)\n\t"
        // fcontext_t of the suspended context
        "bis   $31, $16, $1\n\t"
        "bis   $31, $30, $16\n\t"
        // switch to the target
        "bis   $31, $1, $30\n\t"
        "ldq   $15, 0($30)\n\t"
        "ldq   $29, 8($30)\n\t"
        "ldq   $1, 0x10($30)\n\t"
        "lda   $30, " BOOST_CONTEXT_INLINE_FRAME "($30)\n\t"
        "jmp   $31, ($1)\n"
        "1:\n\t"
        : "+r"( fctx), "+r"( vp_reg), "+r"( fn_reg)
        :
        : BOOST_CONTEXT_INLINE_CLOBBERS);
    vp = vp_reg;
    fn = fn_reg;
    return fctx;
}

}}}

#undef BOOST_CONTEXT_INLINE_FRAME
#undef BOOST_CONTEXT_INLINE_CLOBBERS

#endif // BOOST_CONTEXT_DETAIL_FCONTEXT_ALPHA_SYSV_ELF_INLINE_H
