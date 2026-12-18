
//          Copyright Oliver Kowalke 2026.
// Distributed under the Boost Software License, Version 1.0.
//    (See accompanying file LICENSE_1_0.txt or copy at
//          http://www.boost.org/LICENSE_1_0.txt)

#ifndef BOOST_CONTEXT_DETAIL_FCONTEXT_S390X_SYSV_ELF_INLINE_H
#define BOOST_CONTEXT_DETAIL_FCONTEXT_S390X_SYSV_ELF_INLINE_H

// jump_fcontext() and ontop_fcontext() as GNU inline assembly (s390x, SysV, ELF).
// Selected with BOOST_USE_INLINE_ASM (b2: context-impl=inline-asm,
// CMake: BOOST_CONTEXT_IMPLEMENTATION=inline-asm); make_fcontext() stays in the library
// (src/fcontext.cpp) and shares the context-data layout defined here.
//
// The switch is an asm statement in the caller instead of a call into src/asm/*.S.
// r2, r3 and r4 carry the switch contract; r11, r12 and r13 are saved and restored
// explicitly; every other register except r15 is declared clobbered (the resumed context
// may have changed all of them), so the compiler spills exactly what is live at the call
// site. r11, r12 and r13 can not be declared clobbered: GCC rejects the frame pointer r11
// in a function that has one and, in position-independent code, the GOT pointer r12, and it
// may address its literal pool through r13; Clang accepts r11 without a diagnostic even
// where it is the frame pointer.
//
// Clang ignores the clobbered floating point registers in code compiled with -msoft-float
// and defines no macro that tells: a function compiled so that switches contexts does not
// preserve f8-f15 for a caller that uses hardware floating point (GCC saves them).
//
// Context-data. A fcontext_t addresses its lowest byte. It is placed
// BOOST_CONTEXT_INLINE_FRAME_SIZE bytes below the stack-pointer E the suspended context had
// at its asm statement:
//
//    0x00  r11
//    0x08  r12
//    0x10  r13
//    0x18  resume address         (the `1:` label of the suspending asm statement)
//    0x20  floating point control register
//
// A suspended context is entered with r2 = fctx of the context that left, r3 = its `vp`,
// r4 = its `fn` (0 for jump_fcontext), r11, r12, r13 and the floating point control
// register restored and r15 == E. Every asm statement has this very register contract at
// its resume label, so a context suspended in one statement is resumable from any other.
//
// ontop_fcontext() resumes like jump_fcontext() and passes `fn` along in r4. The resumed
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

#if ! defined(__s390x__) || ! defined(__ELF__) || \
    ! ( defined(__GNUC__) || defined(__clang__) )
# error "BOOST_USE_INLINE_ASM: only s390x SysV ELF with GCC/Clang"
#endif

#if defined(__clang__)
# if __clang_major__ < 12
#  error "BOOST_USE_INLINE_ASM requires Clang >= 12"
# endif
#elif __GNUC__ < 10
# error "BOOST_USE_INLINE_ASM requires GCC >= 10"
#endif

// bytes between the stack-pointer of a suspended context and its context-data
#define BOOST_CONTEXT_INLINE_FRAME_SIZE 48

#define BOOST_CONTEXT_INLINE_FRAME BOOST_STRINGIZE( BOOST_CONTEXT_INLINE_FRAME_SIZE)

// Everything the SysV ABI treats as caller-saved plus the callee-saved registers that are
// not preserved by the switch. r2, r3 and r4 are operands, r15 is restored by the asm;
// r11, r12 and r13 are saved and restored by the asm. An asm statement is no call:
// nothing is implied clobbered. f0-f15 are the leftmost halves of the vector registers
// v0-v15 and cover them whole. v16-v31 are clobbered in every function, not only if the
// translation unit enables the vector facility (__VX__): Clang inlines the switch into a
// function that enables it with __attribute__((target("arch=z13"))) and keeps values in
// v16-v31 there (GCC refuses to inline the switch into such a function). GCC and Clang
// accept these names without the vector facility and ignore them where it is disabled.
#define BOOST_CONTEXT_INLINE_CLOBBERS \
    "r0", "r1", "r5", "r6", "r7", "r8", "r9", "r10", "r14", \
    "f0", "f1", "f2", "f3", "f4", "f5", "f6", "f7", \
    "f8", "f9", "f10", "f11", "f12", "f13", "f14", "f15", \
    "v16", "v17", "v18", "v19", "v20", "v21", "v22", "v23", \
    "v24", "v25", "v26", "v27", "v28", "v29", "v30", "v31", \
    "memory", "cc"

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
    register void * fctx __asm__("r2") = to;
    register void * vp_reg __asm__("r3") = vp_in;
    register transfer_t (* fn_reg)( transfer_t) __asm__("r4") = fn_in;
    __asm__ __volatile__(
        // resume address of the target first, the branch at the end depends on it
        "lg    %%r5, 24(%%r2)\n\t"
        // context-data below the stack-pointer of the current context
        "aghi  %%r15, -" BOOST_CONTEXT_INLINE_FRAME "\n\t"
        "larl  %%r1, 1f\n\t"
        "stg   %%r1, 24(%%r15)\n\t"
        "stmg  %%r11, %%r13, 0(%%r15)\n\t"
        "stfpc 32(%%r15)\n\t"
        // restore the target through its fcontext_t
        "lmg   %%r11, %%r13, 0(%%r2)\n\t"
        "lfpc  32(%%r2)\n\t"
        // fcontext_t of the suspended context; the stack-pointer of the target releases
        // its context-data
        "lgr   %%r0, %%r15\n\t"
        "la    %%r15, " BOOST_CONTEXT_INLINE_FRAME "(%%r2)\n\t"
        "lgr   %%r2, %%r0\n\t"
        "br    %%r5\n"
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

#endif // BOOST_CONTEXT_DETAIL_FCONTEXT_S390X_SYSV_ELF_INLINE_H
