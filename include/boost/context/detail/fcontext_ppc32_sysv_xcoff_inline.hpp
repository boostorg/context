
//          Copyright Oliver Kowalke 2026.
// Distributed under the Boost Software License, Version 1.0.
//    (See accompanying file LICENSE_1_0.txt or copy at
//          http://www.boost.org/LICENSE_1_0.txt)

#ifndef BOOST_CONTEXT_DETAIL_FCONTEXT_PPC32_SYSV_XCOFF_INLINE_H
#define BOOST_CONTEXT_DETAIL_FCONTEXT_PPC32_SYSV_XCOFF_INLINE_H

// jump_fcontext() and ontop_fcontext() as GNU inline assembly (ppc32, SysV, XCOFF).
// Selected with BOOST_USE_INLINE_ASM (b2: context-impl=inline-asm,
// CMake: BOOST_CONTEXT_IMPLEMENTATION=inline-asm); make_fcontext() stays in the library
// (src/fcontext.cpp) and shares the context-data layout defined here.
//
// The switch is an asm statement in the caller instead of a call into src/asm/*.S.
// r3, r4 and r5 carry the switch contract; r2 (TOC), r30 and r31 are saved and restored
// explicitly; r13 is callee-saved on 32-bit AIX and declared clobbered, so the compiler
// spills it around the switch; every other register except r1 is declared clobbered (the
// resumed context may have changed all of them), so the compiler spills exactly what is
// live at the call site.
//
// Context-data. A fcontext_t addresses its lowest byte. It is placed
// BOOST_CONTEXT_INLINE_FRAME_SIZE bytes (the 224 byte AIX stack floor plus 32 bytes of data)
// below the stack-pointer E the suspended context had at its asm statement:
//
//    0x00  back chain             (old r1, stored by stwu)
//    0x04  r2                     (TOC)
//    0x08  FPSCR                  (hard-float only)
//    0x10  r30
//    0x14  r31
//    0x18  resume address         (the L..bc_res%= label of the suspending asm statement)
//
// A suspended context is entered with r3 = fctx of the context that left, r4 = its `vp`,
// r5 = its `fn` (0 for jump_fcontext), r2, r30 and r31 restored and r1 == E. Every asm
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

#if ! defined(_AIX) || defined(__powerpc64__) || \
    ! ( defined(__GNUC__) || defined(__clang__) )
# error "BOOST_USE_INLINE_ASM: only ppc32 SysV XCOFF with GCC/Clang"
#endif

#if defined(__clang__)
# if __clang_major__ < 12
#  error "BOOST_USE_INLINE_ASM requires Clang >= 12"
# endif
#elif __GNUC__ < 10
# error "BOOST_USE_INLINE_ASM requires GCC >= 10"
#endif

// bytes between the stack-pointer of a suspended context and its context-data
#define BOOST_CONTEXT_INLINE_FRAME_SIZE 256

#define BOOST_CONTEXT_INLINE_FRAME BOOST_STRINGIZE( BOOST_CONTEXT_INLINE_FRAME_SIZE)

// floating point status and control register. Every FPSCR instruction synchronizes floating
// point execution, and the contexts of a thread usually share its control bits RN, NI and
// VE-XE, which the ABI preserves across calls. mffs puts the FPSCR into the low word of f0
// and leaves the high word undefined; the switch compares only the least significant byte
// (offset 15, big-endian), which holds the control bits, with the one just saved for the
// suspended context (r3). The status and exception bits change with most floating-point
// instructions and are volatile: where the control bits match, the resumed context gets them
// from the suspended one, as after a call. Where the control bits differ, the switch loads
// the whole FPSCR of the resumed context: enabling an exception whose bit another context
// has set would raise it (FEX). The load sits behind the bctr of the switch
// (BOOST_CONTEXT_INLINE_RESTORE_FPU_COLD), so that no branch is taken where the control bits
// match.
#if defined(_SOFT_FLOAT) || defined(__NO_FPRS__)
# define BOOST_CONTEXT_INLINE_SAVE_FPU
# define BOOST_CONTEXT_INLINE_RESTORE_FPU
# define BOOST_CONTEXT_INLINE_RESTORE_FPU_COLD
#else
# define BOOST_CONTEXT_INLINE_SAVE_FPU \
    "mffs  0\n\t" \
    "stfd  0, 8(1)\n\t"
# define BOOST_CONTEXT_INLINE_RESTORE_FPU \
    "lbz   11, 15(1)\n\t" \
    "lbz   12, 15(3)\n\t" \
    "cmpw  7, 11, 12\n\t" \
    "bne   7, L..bc_fpscr%=\n" \
    "L..bc_fpscr_done%=:\n\t"
# define BOOST_CONTEXT_INLINE_RESTORE_FPU_COLD \
    "L..bc_fpscr%=:\n\t" \
    "lfd   0, 8(1)\n\t" \
    "mtfsf 0xff, 0\n\t" \
    "b     L..bc_fpscr_done%=\n"
#endif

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
# if defined(__EXTABI__)
#  define BOOST_CONTEXT_INLINE_CLOBBERS_ALTIVEC_HIGH \
    , "v20", "v21", "v22", "v23", "v24", "v25", "v26", "v27", \
      "v28", "v29", "v30", "v31"
# else
#  define BOOST_CONTEXT_INLINE_CLOBBERS_ALTIVEC_HIGH
# endif
# define BOOST_CONTEXT_INLINE_CLOBBERS_ALTIVEC \
    , "v0", "v1", "v2", "v3", "v4", "v5", "v6", "v7", \
      "v8", "v9", "v10", "v11", "v12", "v13", "v14", "v15", \
      "v16", "v17", "v18", "v19" \
      BOOST_CONTEXT_INLINE_CLOBBERS_ALTIVEC_HIGH
#else
# define BOOST_CONTEXT_INLINE_CLOBBERS_ALTIVEC
#endif

// GCC numbers vs0-vs31 and vs32-vs63 as the hard registers of fr0-fr31 and v0-v31, which
// are clobbered already. Naming them twice takes the asm statement past the number of
// register stores per instruction that GCC's loop invariant motion records, which ends in
// an internal compiler error at -O3 or with -fira-loop-pressure (GCC 11 to 16).
#if defined(__VSX__) && defined(__clang__)
# if defined(__EXTABI__)
#  define BOOST_CONTEXT_INLINE_CLOBBERS_VSX_HIGH \
    , "vs52", "vs53", "vs54", "vs55", "vs56", "vs57", "vs58", "vs59", \
      "vs60", "vs61", "vs62", "vs63"
# else
#  define BOOST_CONTEXT_INLINE_CLOBBERS_VSX_HIGH
# endif
# define BOOST_CONTEXT_INLINE_CLOBBERS_VSX \
    , "vs0", "vs1", "vs2", "vs3", "vs4", "vs5", "vs6", "vs7", \
      "vs8", "vs9", "vs10", "vs11", "vs12", "vs13", "vs14", "vs15", \
      "vs16", "vs17", "vs18", "vs19", "vs20", "vs21", "vs22", "vs23", \
      "vs24", "vs25", "vs26", "vs27", "vs28", "vs29", "vs30", "vs31", \
      "vs32", "vs33", "vs34", "vs35", "vs36", "vs37", "vs38", "vs39", \
      "vs40", "vs41", "vs42", "vs43", "vs44", "vs45", "vs46", "vs47", \
      "vs48", "vs49", "vs50", "vs51" \
      BOOST_CONTEXT_INLINE_CLOBBERS_VSX_HIGH
#else
# define BOOST_CONTEXT_INLINE_CLOBBERS_VSX
#endif

// Everything the SysV ABI treats as caller-saved plus the callee-saved registers that are
// not preserved by the switch. r3, r4 and r5 are operands, r1, r2, r30 and r31 are
// restored by the asm. An asm statement is no call: nothing is implied clobbered.
#define BOOST_CONTEXT_INLINE_CLOBBERS \
    "r0", "r6", "r7", "r8", "r9", "r10", "r11", "r12", \
    "r13", "r14", "r15", "r16", "r17", "r18", "r19", "r20", "r21", \
    "r22", "r23", "r24", "r25", "r26", "r27", "r28", "r29" \
    BOOST_CONTEXT_INLINE_CLOBBERS_FP \
    BOOST_CONTEXT_INLINE_CLOBBERS_ALTIVEC \
    BOOST_CONTEXT_INLINE_CLOBBERS_VSX \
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
        // context-data below the stack floor of the current context
        "stwu  1, -" BOOST_CONTEXT_INLINE_FRAME "(1)\n\t"
        "bcl   20, 31, L..bc_pc%=\n\t"
        "L..bc_pc%=:\n\t"
        "mflr  12\n\t"
        "addi  12, 12, L..bc_res%=-L..bc_pc%=\n\t"
        "stw   12, 24(1)\n\t"
        "stw   2, 4(1)\n\t"
        BOOST_CONTEXT_INLINE_SAVE_FPU
        "stw   30, 16(1)\n\t"
        "stw   31, 20(1)\n\t"
        // fcontext_t of the suspended context
        "mr    12, 3\n\t"
        "mr    3, 1\n\t"
        // switch to the target
        "mr    1, 12\n\t"
        "lwz   2, 4(1)\n\t"
        BOOST_CONTEXT_INLINE_RESTORE_FPU
        "lwz   30, 16(1)\n\t"
        "lwz   31, 20(1)\n\t"
        "lwz   12, 24(1)\n\t"
        "addi  1, 1, " BOOST_CONTEXT_INLINE_FRAME "\n\t"
        "mtctr 12\n\t"
        "bctr\n"
        // load of the FPSCR, reached only where its control bits differ
        BOOST_CONTEXT_INLINE_RESTORE_FPU_COLD
        "L..bc_res%=:\n\t"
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
#undef BOOST_CONTEXT_INLINE_CLOBBERS_FP
#undef BOOST_CONTEXT_INLINE_CLOBBERS_ALTIVEC
#undef BOOST_CONTEXT_INLINE_CLOBBERS_ALTIVEC_HIGH
#undef BOOST_CONTEXT_INLINE_CLOBBERS_VSX
#undef BOOST_CONTEXT_INLINE_CLOBBERS_VSX_HIGH
#undef BOOST_CONTEXT_INLINE_CLOBBERS

#endif // BOOST_CONTEXT_DETAIL_FCONTEXT_PPC32_SYSV_XCOFF_INLINE_H
