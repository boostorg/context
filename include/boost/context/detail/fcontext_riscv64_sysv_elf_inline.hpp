
//          Copyright Oliver Kowalke 2026.
// Distributed under the Boost Software License, Version 1.0.
//    (See accompanying file LICENSE_1_0.txt or copy at
//          http://www.boost.org/LICENSE_1_0.txt)

#ifndef BOOST_CONTEXT_DETAIL_FCONTEXT_RISCV64_SYSV_ELF_INLINE_H
#define BOOST_CONTEXT_DETAIL_FCONTEXT_RISCV64_SYSV_ELF_INLINE_H

// jump_fcontext() and ontop_fcontext() as GNU inline assembly (riscv64, SysV, ELF).
// Selected with BOOST_USE_INLINE_ASM (b2: context-impl=inline-asm,
// CMake: BOOST_CONTEXT_IMPLEMENTATION=inline-asm); make_fcontext() stays in the library
// (src/fcontext.cpp) and shares the context-data layout defined here.
//
// The switch is an asm statement in the caller instead of a call into src/asm/*.S.
// a0, a1 and a2 carry the switch contract; s0 and s1 are saved and restored explicitly;
// every other register except sp, gp and tp is declared clobbered (the resumed context may
// have changed all of them), so the compiler spills exactly what is live at the call site.
// s1 is the base pointer of Clang in functions with a variable-sized object and an
// over-aligned local: a register reserved that way is not preserved when an asm statement
// declares it clobbered, and Clang does not warn about it.
//
// Context-data. A fcontext_t addresses its lowest byte. It is placed
// BOOST_CONTEXT_INLINE_FRAME_SIZE bytes below the stack-pointer E the suspended context had
// at its asm statement:
//
//    0x00  s0
//    0x08  resume address         (the `1:` label of the suspending asm statement)
//    0x10  s1
//    0x18  unused
//
// A suspended context is entered with a0 = fctx of the context that left, a1 = its `vp`,
// a2 = its `fn` (0 for jump_fcontext), s0 and s1 restored and sp == E. Every asm statement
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

#if ! defined(__riscv) || ( __riscv_xlen != 64) || ! defined(__ELF__) || \
    ! ( defined(__GNUC__) || defined(__clang__) )
# error "BOOST_USE_INLINE_ASM: only riscv64 SysV ELF with GCC/Clang"
#endif

#if defined(__clang__)
# if __clang_major__ < 12
#  error "BOOST_USE_INLINE_ASM requires Clang >= 12"
# endif
#elif __GNUC__ < 10
# error "BOOST_USE_INLINE_ASM requires GCC >= 10"
#endif

// The switch does not maintain the Zicfiss shadow stack. -fcf-protection=return and =full
// mark the object as shadow stack compatible, so the loader may enable the shadow stack and
// the first return across a switch would fault. -fcf-protection=branch (Zicfilp) needs no
// change: the switch and the trampoline are entered through t2 (x7), a software-guarded jump
// that needs no landing pad.
#if defined(__riscv_shadow_stack)
# error "BOOST_USE_INLINE_ASM does not support the Zicfiss shadow stack; compile with -fcf-protection=branch or use context-impl=fcontext"
#endif

// bytes between the stack-pointer of a suspended context and its context-data
#define BOOST_CONTEXT_INLINE_FRAME_SIZE 32

#define BOOST_CONTEXT_INLINE_FRAME BOOST_STRINGIZE( BOOST_CONTEXT_INLINE_FRAME_SIZE)

// Everything the SysV ABI treats as caller-saved plus the callee-saved registers that are
// not preserved by the switch. a0, a1 and a2 are operands, sp is restored by the asm;
// gp and tp are fixed by the ABI and never touched. An asm statement is no call: nothing
// is implied clobbered.
#if defined(__riscv_flen)
# define BOOST_CONTEXT_INLINE_CLOBBERS_FP \
    , "f0", "f1", "f2", "f3", "f4", "f5", "f6", "f7", \
      "f8", "f9", "f10", "f11", "f12", "f13", "f14", "f15", \
      "f16", "f17", "f18", "f19", "f20", "f21", "f22", "f23", \
      "f24", "f25", "f26", "f27", "f28", "f29", "f30", "f31"
#else
# define BOOST_CONTEXT_INLINE_CLOBBERS_FP
#endif

// The vector registers are declared clobbered whenever the compiler knows them, not only if
// the translation unit enables V: a function with __attribute__(( target( "arch=+v"))) keeps
// vector values there and inlines the switch (GCC 15 and later, Clang 19 and later). GCC 12
// and older allocate no vector registers. Clang 14 to 17 do not know vl and vtype, and LLVM
// treats every asm statement as a write of vl and vtype anyway.
#define BOOST_CONTEXT_INLINE_CLOBBERS_V \
    , "v0", "v1", "v2", "v3", "v4", "v5", "v6", "v7", \
      "v8", "v9", "v10", "v11", "v12", "v13", "v14", "v15", \
      "v16", "v17", "v18", "v19", "v20", "v21", "v22", "v23", \
      "v24", "v25", "v26", "v27", "v28", "v29", "v30", "v31"
#if defined(__clang__)
# if __clang_major__ >= 14 || defined(__riscv_vector)
#  define BOOST_CONTEXT_INLINE_CLOBBERS_VECTOR BOOST_CONTEXT_INLINE_CLOBBERS_V
# else
#  define BOOST_CONTEXT_INLINE_CLOBBERS_VECTOR
# endif
#elif __GNUC__ >= 13
# define BOOST_CONTEXT_INLINE_CLOBBERS_VECTOR BOOST_CONTEXT_INLINE_CLOBBERS_V , "vl", "vtype"
#else
# define BOOST_CONTEXT_INLINE_CLOBBERS_VECTOR
#endif

// GCC 14 and later set frm for a vector intrinsic with an explicit rounding mode
// (__riscv_*_rm) and restore the dynamic rounding mode only before calls and returns, not
// before an asm statement: the context the switch resumes runs with such a static rounding
// mode, and frm is declared clobbered so that GCC sets it again behind the switch. Clang
// restores frm right behind each of these intrinsics.
#if ! defined(__clang__) && __GNUC__ >= 14
# define BOOST_CONTEXT_INLINE_CLOBBERS_FRM , "frm"
#else
# define BOOST_CONTEXT_INLINE_CLOBBERS_FRM
#endif

#define BOOST_CONTEXT_INLINE_CLOBBERS \
    "ra", "t0", "t1", "t2", "t3", "t4", "t5", "t6", \
    "a3", "a4", "a5", "a6", "a7", \
    "s2", "s3", "s4", "s5", "s6", "s7", "s8", "s9", "s10", "s11" \
    BOOST_CONTEXT_INLINE_CLOBBERS_FP \
    BOOST_CONTEXT_INLINE_CLOBBERS_VECTOR \
    BOOST_CONTEXT_INLINE_CLOBBERS_FRM \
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
        "addi  sp, sp, -" BOOST_CONTEXT_INLINE_FRAME "\n\t"
        // resume address of the target first: the jump depends on nothing but this load
        "ld    t2, 8(a0)\n\t"
        "lla   t0, 1f\n\t"
        "sd    t0, 8(sp)\n\t"
        "sd    s0, 0(sp)\n\t"
        "sd    s1, 16(sp)\n\t"
        // registers of the target
        "ld    s0, 0(a0)\n\t"
        "ld    s1, 16(a0)\n\t"
        // sp moves to the target stack only after its context-data has been read: a signal
        // handler may overwrite the context-data from then on
        "mv    t0, sp\n\t"
        "addi  sp, a0, " BOOST_CONTEXT_INLINE_FRAME "\n\t"
        // fcontext_t of the suspended context
        "mv    a0, t0\n\t"
        // t2 (x7) is no link register: a jump through ra (x1) or t0 (x5) counts as a return
        // for the return-address stack, which would predict the target wrongly
        "jr    t2\n"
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
#undef BOOST_CONTEXT_INLINE_CLOBBERS_V
#undef BOOST_CONTEXT_INLINE_CLOBBERS_VECTOR
#undef BOOST_CONTEXT_INLINE_CLOBBERS_FRM
#undef BOOST_CONTEXT_INLINE_CLOBBERS

#endif // BOOST_CONTEXT_DETAIL_FCONTEXT_RISCV64_SYSV_ELF_INLINE_H
