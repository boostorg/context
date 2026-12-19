
//          Copyright Oliver Kowalke 2026.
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
// $16, $17 and $18 carry the switch contract; $15, the global pointer $29 and the
// callee-saved registers $9 - $14 and $f2 - $f9 are saved and restored explicitly; every
// other register except $30, $31 and the FP zero register $f31 is declared clobbered (the
// resumed context may have changed all of them), so the compiler spills what is live in
// them at the call site.
//
// Declaring the callee-saved registers clobbered instead makes GCC (13 to 17) move the
// values it keeps in them between registers and stack slots at the borders of loops; such
// a move can end up at the start of an exception landing pad, ahead of the
// `ldah $29,0($26)` that computes the global pointer from the address of the landing pad,
// and the catch handler or cleanup then runs with a wrong global pointer. Saved by the asm
// statement, $f2 - $f9 also stay intact in code built with -mno-fp-regs, where GCC ignores
// clobbered floating point registers.
//
// Context-data. A fcontext_t addresses its lowest byte. It is placed
// BOOST_CONTEXT_INLINE_FRAME_SIZE bytes below the stack-pointer E the suspended context had
// at its asm statement:
//
//    0x00  $15 (frame pointer)
//    0x08  $29 (global pointer)
//    0x10  resume address         (the `1:` label of the suspending asm statement)
//    0x18  $9 - $14
//    0x48  $f2 - $f9
//
// A suspended context is entered with $16 = fctx of the context that left, $17 = its `vp`,
// $18 = its `fn` (0 for jump_fcontext), $9 - $15, $29 and $f2 - $f9 restored and
// $30 == E. Every asm statement has this very register contract at its resume label, so a
// context suspended in one statement is resumable from any other.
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
#define BOOST_CONTEXT_INLINE_FRAME_SIZE 144

#define BOOST_CONTEXT_INLINE_FRAME BOOST_STRINGIZE( BOOST_CONTEXT_INLINE_FRAME_SIZE)

// Everything the SysV ABI treats as caller-saved. $16, $17 and $18 are operands, $30 is
// restored by the asm, $9 - $15, $29 and $f2 - $f9 are saved and restored by the asm. $31
// and $f31 are the zero registers. An asm statement is no call: nothing is implied
// clobbered.
#define BOOST_CONTEXT_INLINE_CLOBBERS \
    "$0", "$1", "$2", "$3", "$4", "$5", "$6", "$7", "$8", \
    "$19", "$20", "$21", "$22", "$23", "$24", "$25", "$26", "$27", "$28", \
    "$f0", "$f1", "$f10", "$f11", "$f12", "$f13", "$f14", "$f15", \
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
    // A register variable keeps its register only if no call comes between its
    // initialization and the asm statement or between the asm statement and the read of
    // the output; GCC -O0 inserts such calls for -fsanitize=thread accesses through `vp`
    // and `fn`. Hence the plain copies on both sides.
    void * const vp_in = vp;
    transfer_t (* const fn_in)( transfer_t) = fn;
    register void * fctx __asm__("$16") = to;
    register void * vp_reg __asm__("$17") = vp_in;
    register transfer_t (* fn_reg)( transfer_t) __asm__("$18") = fn_in;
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
        // callee-saved registers
        "stq   $9, 0x18($30)\n\t"
        "stq   $10, 0x20($30)\n\t"
        "stq   $11, 0x28($30)\n\t"
        "stq   $12, 0x30($30)\n\t"
        "stq   $13, 0x38($30)\n\t"
        "stq   $14, 0x40($30)\n\t"
        "stt   $f2, 0x48($30)\n\t"
        "stt   $f3, 0x50($30)\n\t"
        "stt   $f4, 0x58($30)\n\t"
        "stt   $f5, 0x60($30)\n\t"
        "stt   $f6, 0x68($30)\n\t"
        "stt   $f7, 0x70($30)\n\t"
        "stt   $f8, 0x78($30)\n\t"
        "stt   $f9, 0x80($30)\n\t"
        // fcontext_t of the suspended context
        "bis   $31, $16, $1\n\t"
        "bis   $31, $30, $16\n\t"
        // switch to the target; its resume address first, the jmp depends on nothing else
        "bis   $31, $1, $30\n\t"
        "ldq   $1, 0x10($30)\n\t"
        "ldq   $15, 0($30)\n\t"
        "ldq   $29, 8($30)\n\t"
        "ldq   $9, 0x18($30)\n\t"
        "ldq   $10, 0x20($30)\n\t"
        "ldq   $11, 0x28($30)\n\t"
        "ldq   $12, 0x30($30)\n\t"
        "ldq   $13, 0x38($30)\n\t"
        "ldq   $14, 0x40($30)\n\t"
        "ldt   $f2, 0x48($30)\n\t"
        "ldt   $f3, 0x50($30)\n\t"
        "ldt   $f4, 0x58($30)\n\t"
        "ldt   $f5, 0x60($30)\n\t"
        "ldt   $f6, 0x68($30)\n\t"
        "ldt   $f7, 0x70($30)\n\t"
        "ldt   $f8, 0x78($30)\n\t"
        "ldt   $f9, 0x80($30)\n\t"
        "lda   $30, " BOOST_CONTEXT_INLINE_FRAME "($30)\n\t"
        "jmp   $31, ($1)\n"
        "1:\n\t"
        : "+r"( fctx), "+r"( vp_reg), "+r"( fn_reg)
        :
        : BOOST_CONTEXT_INLINE_CLOBBERS);
    void * const fctx_out = fctx;
    void * const vp_out = vp_reg;
    transfer_t (* const fn_out)( transfer_t) = fn_reg;
    vp = vp_out;
    fn = fn_out;
    return fctx_out;
}

}}}

#undef BOOST_CONTEXT_INLINE_FRAME
#undef BOOST_CONTEXT_INLINE_CLOBBERS

#endif // BOOST_CONTEXT_DETAIL_FCONTEXT_ALPHA_SYSV_ELF_INLINE_H
