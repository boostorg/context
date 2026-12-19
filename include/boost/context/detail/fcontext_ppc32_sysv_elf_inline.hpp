
//          Copyright Oliver Kowalke 2026.
// Distributed under the Boost Software License, Version 1.0.
//    (See accompanying file LICENSE_1_0.txt or copy at
//          http://www.boost.org/LICENSE_1_0.txt)

#ifndef BOOST_CONTEXT_DETAIL_FCONTEXT_PPC32_SYSV_ELF_INLINE_H
#define BOOST_CONTEXT_DETAIL_FCONTEXT_PPC32_SYSV_ELF_INLINE_H

// jump_fcontext() and ontop_fcontext() as GNU inline assembly (ppc32, SysV, ELF).
// Selected with BOOST_USE_INLINE_ASM (b2: context-impl=inline-asm,
// CMake: BOOST_CONTEXT_IMPLEMENTATION=inline-asm); make_fcontext() stays in the library
// (src/fcontext.cpp) and shares the context-data layout defined here.
//
// The switch is an asm statement in the caller instead of a call into src/asm/*.S.
// r3, r4 and r5 carry the switch contract; r30 and r31 are saved and restored explicitly;
// every other register except r1, r2 and r13 is declared clobbered (the resumed context
// may have changed all of them), so the compiler spills exactly what is live at the call
// site. r2 is the thread-local storage pointer and r13 the small data pointer; both are
// never touched.
//
// Context-data. A fcontext_t addresses its lowest byte. It is placed
// BOOST_CONTEXT_INLINE_FRAME_SIZE bytes below the stack-pointer E the suspended context had
// at its asm statement:
//
//    0x00  back chain             (old r1, stored by stwu)
//    0x08  FPSCR                  (hard-float only)
//    0x10  r30
//    0x14  r31
//    0x18  resume address         (the `1:` label of the suspending asm statement)
//
// A suspended context is entered with r3 = fctx of the context that left, r4 = its `vp`,
// r5 = its `fn` (0 for jump_fcontext), r30 and r31 restored and r1 == E. Every asm
// statement has this very register contract at its resume label, so a context suspended
// in one statement is resumable from any other.
//
// ontop_fcontext() resumes like jump_fcontext() and passes `fn` along in r5. The resumed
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

#if ! defined(__powerpc__) || defined(__powerpc64__) || ! defined(__ELF__) || \
    ! ( defined(__GNUC__) || defined(__clang__) )
# error "BOOST_USE_INLINE_ASM: only ppc32 SysV ELF with GCC/Clang"
#endif

#if defined(__clang__)
# if __clang_major__ < 12
#  error "BOOST_USE_INLINE_ASM requires Clang >= 12"
# endif
#elif __GNUC__ < 10
# error "BOOST_USE_INLINE_ASM requires GCC >= 10"
#endif

// bytes between the stack-pointer of a suspended context and its context-data
#define BOOST_CONTEXT_INLINE_FRAME_SIZE 32

#define BOOST_CONTEXT_INLINE_FRAME BOOST_STRINGIZE( BOOST_CONTEXT_INLINE_FRAME_SIZE)

// floating point status and control register. Every FPSCR instruction synchronizes floating
// point execution (mtfsf is execution serialized on the MPC7400 and MPC7450), and the
// contexts of a thread usually share its control bits RN, NI and VE-XE, which the ABI
// preserves across calls. mffs puts the FPSCR into the low word of f0 and leaves the high
// word undefined; the switch compares only the least significant byte, which holds the
// control bits, with the one just saved for the suspended context (r3). The status and
// exception bits change with most floating-point instructions and are volatile: where the
// control bits match, the resumed context gets them from the suspended one, as after a
// call. Where the control bits differ, the switch loads the whole FPSCR of the resumed
// context: enabling an exception whose bit another context has set would raise it (FEX).
// The load sits behind the bctr of the switch (BOOST_CONTEXT_INLINE_RESTORE_FPU_COLD), so
// that no branch is taken where the control bits match.
#if defined(_SOFT_FLOAT) || defined(__NO_FPRS__)
# define BOOST_CONTEXT_INLINE_SAVE_FPU
# define BOOST_CONTEXT_INLINE_RESTORE_FPU
# define BOOST_CONTEXT_INLINE_RESTORE_FPU_COLD
#else
// offset of the least significant byte of the FPSCR image at 0x08, the control bits
# if defined(__BYTE_ORDER__) && ( __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__)
#  define BOOST_CONTEXT_INLINE_FPSCR_CONTROL "8"
# else
#  define BOOST_CONTEXT_INLINE_FPSCR_CONTROL "15"
# endif
# define BOOST_CONTEXT_INLINE_SAVE_FPU \
    "mffs  %%f0\n\t" \
    "stfd  %%f0, 8(%%r1)\n\t"
# define BOOST_CONTEXT_INLINE_RESTORE_FPU \
    "lbz   %%r11, " BOOST_CONTEXT_INLINE_FPSCR_CONTROL "(%%r1)\n\t" \
    "lbz   %%r12, " BOOST_CONTEXT_INLINE_FPSCR_CONTROL "(%%r3)\n\t" \
    "cmpw  %%cr7, %%r11, %%r12\n\t" \
    "bne   %%cr7, 3f\n" \
    "4:\n\t"
# define BOOST_CONTEXT_INLINE_RESTORE_FPU_COLD \
    "3:\n\t" \
    "lfd   %%f0, 8(%%r1)\n\t" \
    "mtfsf 0xff, %%f0\n\t" \
    "b     4b\n"
#endif

// Everything the SysV ABI treats as caller-saved plus the callee-saved registers that are
// not preserved by the switch. r3, r4 and r5 are operands, r1, r30 and r31 are restored
// by the asm. r2 and r13 are fixed by the ABI and never touched. An asm statement is no
// call: nothing is implied clobbered.
#if defined(_SOFT_FLOAT) || defined(__NO_FPRS__)
# define BOOST_CONTEXT_INLINE_CLOBBERS_FP
#else
# define BOOST_CONTEXT_INLINE_CLOBBERS_FP \
    , "fr0", "fr1", "fr2", "fr3", "fr4", "fr5", "fr6", "fr7", \
      "fr8", "fr9", "fr10", "fr11", "fr12", "fr13", "fr14", "fr15", \
      "fr16", "fr17", "fr18", "fr19", "fr20", "fr21", "fr22", "fr23", \
      "fr24", "fr25", "fr26", "fr27", "fr28", "fr29", "fr30", "fr31"
#endif

#if defined(__ALTIVEC__)
# define BOOST_CONTEXT_INLINE_CLOBBERS_ALTIVEC \
    , "v0", "v1", "v2", "v3", "v4", "v5", "v6", "v7", \
      "v8", "v9", "v10", "v11", "v12", "v13", "v14", "v15", \
      "v16", "v17", "v18", "v19", "v20", "v21", "v22", "v23", \
      "v24", "v25", "v26", "v27", "v28", "v29", "v30", "v31"
#else
# define BOOST_CONTEXT_INLINE_CLOBBERS_ALTIVEC
#endif

#define BOOST_CONTEXT_INLINE_CLOBBERS \
    "r0", "r6", "r7", "r8", "r9", "r10", "r11", "r12", \
    "r14", "r15", "r16", "r17", "r18", "r19", "r20", "r21", \
    "r22", "r23", "r24", "r25", "r26", "r27", "r28", "r29" \
    BOOST_CONTEXT_INLINE_CLOBBERS_FP \
    BOOST_CONTEXT_INLINE_CLOBBERS_ALTIVEC \
    , "cr0", "cr1", "cr2", "cr3", "cr4", "cr5", "cr6", "cr7", \
      "lr", "ctr", "xer", "memory", "cc"

namespace boost {
namespace context {
namespace detail {

// Suspends the current context, resumes `to` and returns the fctx of the suspended
// context. `vp` and `fn` are updated to the values the resuming context passes.
BOOST_FORCEINLINE
void * inline_switch( fcontext_t const to, void * & vp, transfer_t (* & fn)( transfer_t) ) {
    register void * fctx __asm__("r3") = to;
    register void * vp_reg __asm__("r4") = vp;
    register transfer_t (* fn_reg)( transfer_t) __asm__("r5") = fn;
    __asm__ __volatile__(
        // context-data below the stack-pointer of the current context
        "stwu  %%r1, -" BOOST_CONTEXT_INLINE_FRAME "(%%r1)\n\t"
        "bcl   20, 31, 2f\n\t"
        "2:\n\t"
        "mflr  %%r12\n\t"
        "addi  %%r12, %%r12, 1f-2b\n\t"
        "stw   %%r12, 24(%%r1)\n\t"
        BOOST_CONTEXT_INLINE_SAVE_FPU
        "stw   %%r30, 16(%%r1)\n\t"
        "stw   %%r31, 20(%%r1)\n\t"
        // fcontext_t of the suspended context
        "mr    %%r12, %%r3\n\t"
        "mr    %%r3, %%r1\n\t"
        // switch to the target
        "mr    %%r1, %%r12\n\t"
        BOOST_CONTEXT_INLINE_RESTORE_FPU
        "lwz   %%r30, 16(%%r1)\n\t"
        "lwz   %%r31, 20(%%r1)\n\t"
        "lwz   %%r12, 24(%%r1)\n\t"
        "addi  %%r1, %%r1, " BOOST_CONTEXT_INLINE_FRAME "\n\t"
        "mtctr %%r12\n\t"
        "bctr\n"
        // load of the FPSCR, reached only where its control bits differ
        BOOST_CONTEXT_INLINE_RESTORE_FPU_COLD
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
#undef BOOST_CONTEXT_INLINE_SAVE_FPU
#undef BOOST_CONTEXT_INLINE_RESTORE_FPU
#undef BOOST_CONTEXT_INLINE_RESTORE_FPU_COLD
#undef BOOST_CONTEXT_INLINE_FPSCR_CONTROL
#undef BOOST_CONTEXT_INLINE_CLOBBERS_FP
#undef BOOST_CONTEXT_INLINE_CLOBBERS_ALTIVEC
#undef BOOST_CONTEXT_INLINE_CLOBBERS

#endif // BOOST_CONTEXT_DETAIL_FCONTEXT_PPC32_SYSV_ELF_INLINE_H
