
//          Copyright Oliver Kowalke 2026.
// Distributed under the Boost Software License, Version 1.0.
//    (See accompanying file LICENSE_1_0.txt or copy at
//          http://www.boost.org/LICENSE_1_0.txt)

#ifndef BOOST_CONTEXT_DETAIL_FCONTEXT_LOONGARCH64_SYSV_ELF_INLINE_H
#define BOOST_CONTEXT_DETAIL_FCONTEXT_LOONGARCH64_SYSV_ELF_INLINE_H

// jump_fcontext() and ontop_fcontext() as GNU inline assembly (loongarch64, SysV, ELF).
// Selected with BOOST_USE_INLINE_ASM (b2: context-impl=inline-asm,
// CMake: BOOST_CONTEXT_IMPLEMENTATION=inline-asm); make_fcontext() stays in the library
// (src/fcontext.cpp) and shares the context-data layout defined here.
//
// The switch is an asm statement in the caller instead of a call into src/asm/*.S.
// a0, a1 and a2 carry the switch contract; fp and s8 are saved and restored explicitly;
// every other register except sp, tp and the reserved r21 is declared clobbered (the
// resumed context may have changed all of them), so the compiler spills exactly what is
// live at the call site. s8 is the base pointer of Clang in functions with a variable-sized
// object and an over-aligned local: a register reserved that way is not preserved when an
// asm statement declares it clobbered, and Clang does not warn about it.
//
// Context-data. A fcontext_t addresses its lowest byte. It is placed
// BOOST_CONTEXT_INLINE_FRAME_SIZE bytes below the stack-pointer E the suspended context had
// at its asm statement:
//
//    0x00  fp
//    0x08  resume address         (the `1:` label of the suspending asm statement)
//    0x10  s8
//    0x18  unused
//
// A suspended context is entered with a0 = fctx of the context that left, a1 = its `vp`,
// a2 = its `fn` (0 for jump_fcontext), fp and s8 restored and sp == E. Every asm statement
// has this very register contract at its resume label, so a context suspended in one
// statement is resumable from any other.
//
// ontop_fcontext() resumes like jump_fcontext() and passes `fn` along in a2. The resumed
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

#if ! defined(__loongarch64) || ! defined(__ELF__) || \
    ! ( defined(__GNUC__) || defined(__clang__) )
# error "BOOST_USE_INLINE_ASM: only loongarch64 SysV ELF with GCC/Clang"
#endif

// Clang 16 rejects the register names a0-a2 of the register variables and the clobbers
// $fcc0-$fcc7 (unknown register name)
#if defined(__clang__)
# if __clang_major__ < 17
#  error "BOOST_USE_INLINE_ASM requires Clang >= 17 on loongarch64"
# endif
#elif __GNUC__ < 12
# error "BOOST_USE_INLINE_ASM requires GCC >= 12 on loongarch64"
#endif

// bytes between the stack-pointer of a suspended context and its context-data
#define BOOST_CONTEXT_INLINE_FRAME_SIZE 32

#define BOOST_CONTEXT_INLINE_FRAME BOOST_STRINGIZE( BOOST_CONTEXT_INLINE_FRAME_SIZE)

// Everything the SysV ABI treats as caller-saved plus the callee-saved registers that are
// not preserved by the switch. a0, a1 and a2 are operands, sp, fp and s8 are restored by
// the asm; tp and r21 are fixed by the ABI and never touched. An asm statement is no call:
// nothing is implied clobbered.
//
// The FP registers count whenever the target has an FPU (__loongarch_frlen is 0 without
// one), not only with a hard-float ABI: -mabi=lp64s keeps the FPU, and the compiler then
// holds values in $f0-$f31 across the switch; GCC rejects these clobbers without an FPU.
// The LSX and LASX vector registers contain the FP registers, so the clobbers cover them.
#if defined(__loongarch_frlen) && ( __loongarch_frlen != 0 )
# define BOOST_CONTEXT_INLINE_CLOBBERS_FP \
    , "$f0", "$f1", "$f2", "$f3", "$f4", "$f5", "$f6", "$f7", \
      "$f8", "$f9", "$f10", "$f11", "$f12", "$f13", "$f14", "$f15", \
      "$f16", "$f17", "$f18", "$f19", "$f20", "$f21", "$f22", "$f23", \
      "$f24", "$f25", "$f26", "$f27", "$f28", "$f29", "$f30", "$f31", \
      "$fcc0", "$fcc1", "$fcc2", "$fcc3", "$fcc4", "$fcc5", "$fcc6", "$fcc7"
#else
# define BOOST_CONTEXT_INLINE_CLOBBERS_FP
#endif

#define BOOST_CONTEXT_INLINE_CLOBBERS \
    "$ra", "$a3", "$a4", "$a5", "$a6", "$a7", \
    "$t0", "$t1", "$t2", "$t3", "$t4", "$t5", "$t6", "$t7", "$t8", \
    "$s0", "$s1", "$s2", "$s3", "$s4", "$s5", "$s6", "$s7" \
    BOOST_CONTEXT_INLINE_CLOBBERS_FP \
    , "memory"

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
    register void * fctx __asm__("a0") = to;
    register void * vp_reg __asm__("a1") = vp_in;
    register transfer_t (* fn_reg)( transfer_t) __asm__("a2") = fn_in;
    __asm__ __volatile__(
        // context-data below the stack-pointer of the current context
        "addi.d  $sp, $sp, -" BOOST_CONTEXT_INLINE_FRAME "\n\t"
        // resume address of the target first: the jump depends on nothing but this load
        "ld.d   $t1, $a0, 8\n\t"
        "la.local $t0, 1f\n\t"
        "st.d   $t0, $sp, 8\n\t"
        "st.d   $fp, $sp, 0\n\t"
        "st.d   $s8, $sp, 16\n\t"
        // registers of the target
        "ld.d   $fp, $a0, 0\n\t"
        "ld.d   $s8, $a0, 16\n\t"
        // sp moves to the target stack only after its context-data has been read: a signal
        // handler may overwrite the context-data from then on
        "move   $t0, $sp\n\t"
        "addi.d  $sp, $a0, " BOOST_CONTEXT_INLINE_FRAME "\n\t"
        // fcontext_t of the suspended context
        "move   $a0, $t0\n\t"
        // not through ra: the hardware takes jr $ra for a return and would predict the
        // target from its return-address stack
        "jr     $t1\n"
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
#undef BOOST_CONTEXT_INLINE_CLOBBERS_FP
#undef BOOST_CONTEXT_INLINE_CLOBBERS

#endif // BOOST_CONTEXT_DETAIL_FCONTEXT_LOONGARCH64_SYSV_ELF_INLINE_H
