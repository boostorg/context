
//          Copyright Oliver Kowalke 2026.
// Distributed under the Boost Software License, Version 1.0.
//    (See accompanying file LICENSE_1_0.txt or copy at
//          http://www.boost.org/LICENSE_1_0.txt)

#ifndef BOOST_CONTEXT_DETAIL_FCONTEXT_ARM_AAPCS_ELF_INLINE_H
#define BOOST_CONTEXT_DETAIL_FCONTEXT_ARM_AAPCS_ELF_INLINE_H

// jump_fcontext() and ontop_fcontext() as GNU inline assembly (arm, AAPCS, ELF).
// Selected with BOOST_USE_INLINE_ASM (b2: context-impl=inline-asm,
// CMake: BOOST_CONTEXT_IMPLEMENTATION=inline-asm); make_fcontext() stays in the library
// (src/fcontext.cpp) and shares the context-data layout defined here.
//
// The switch is an asm statement in the caller instead of a call into src/asm/*.S.
// r0, r1 and r2 carry the switch contract; r6, r7, r9 and r11 are saved and restored
// explicitly; every other register except sp, r0-r2, r6, r7, r9 and r11 is declared
// clobbered (the resumed context may have changed all of them), so the compiler spills
// exactly what is live at the call site. r6 is restored instead of clobbered because Clang
// uses it as base pointer in functions with a variable-sized object and an over-aligned
// local or (Thumb-2) a large frame: the compiler does not preserve a reserved register
// that an asm statement clobbers.
//
// Context-data. A fcontext_t addresses its lowest byte. It is placed
// BOOST_CONTEXT_INLINE_FRAME_SIZE bytes below the stack-pointer E the suspended context had
// at its asm statement:
//
//    0x00  resume address         (the `1:` label, bit 0 set in Thumb mode)
//    0x04  r6
//    0x08  r7
//    0x0c  r9
//    0x10  r11
//    0x14  lr                     (padding to 8 bytes; lr is clobbered)
//
// A suspended context is entered with r0 = fctx of the context that left, r1 = its `vp`,
// r2 = its `fn` (0 for jump_fcontext), r6/r7/r9/r11 restored and sp == E. Every asm
// statement has this very register contract at its resume label, so a context suspended in
// one statement is resumable from any other.
//
// ontop_fcontext() resumes like jump_fcontext() and passes `fn` along in r2. The resumed
// context calls `fn` itself directly behind its asm statement and returns the result in
// place of the transfer_t it was resumed with. `fn` thus runs on the target stack as an
// ordinary call from compiler generated code: an exception it throws (resume_with(),
// forced_unwind of ~fiber()) unwinds through the call frames of the target, and the asm
// statements need no unwind information. A debugger or profiler that interrupts the
// context inside the few instructions of the asm statement can not unwind it.
//
// This is the AAPCS ELF path. All translation units that switch contexts must agree on
// the floating-point ABI: a soft-float caller does not preserve d8-d15 for a VFP caller.
// In VFP mode (__VFP_FP__ without __SOFTFP__) the FP registers d0-d31 are declared
// clobbered, so the compiler spills the live values at the call site; the switch itself
// only saves r6, r7, r9 and r11. Thumb-1 and ARM architectures older than ARMv5 (no bx)
// are rejected; Thumb-2 resume addresses carry bit 0 and are entered with bx.

#include <boost/config.hpp>

// needs transfer_t, which fcontext.hpp defines before it includes this header
#if ! defined(BOOST_CONTEXT_DETAIL_FCONTEXT_H)
# error "include <boost/context/detail/fcontext.hpp> instead"
#endif

#if ! defined(__arm__) || ! defined(__ELF__) || \
    ! ( defined(__GNUC__) || defined(__clang__) )
# error "BOOST_USE_INLINE_ASM: only arm AAPCS ELF with GCC/Clang"
#endif

#if defined(__clang__)
# if __clang_major__ < 12
#  error "BOOST_USE_INLINE_ASM requires Clang >= 12"
# endif
#elif __GNUC__ < 10
# error "BOOST_USE_INLINE_ASM requires GCC >= 10"
#endif

#if ! defined(__ARM_ARCH) || ( __ARM_ARCH < 5)
# error "BOOST_USE_INLINE_ASM on arm requires ARMv5 or later"
#endif

#if defined(__thumb__) && ! defined(__thumb2__)
# error "BOOST_USE_INLINE_ASM does not support Thumb-1; use context-impl=fcontext"
#endif

#if ! ( defined(__VFP_FP__) || defined(__SOFTFP__) )
# error "BOOST_USE_INLINE_ASM on arm requires a supported floating-point ABI"
#endif

// bytes between the stack-pointer of a suspended context and its context-data
#define BOOST_CONTEXT_INLINE_FRAME_SIZE 24

#define BOOST_CONTEXT_INLINE_FRAME BOOST_STRINGIZE( BOOST_CONTEXT_INLINE_FRAME_SIZE)

#if defined(__thumb__)
# define BOOST_CONTEXT_INLINE_ADR_RESUME \
    "adr.w r3, 1f\n\t" \
    "orr   r3, r3, #1\n\t"
#else
# define BOOST_CONTEXT_INLINE_ADR_RESUME "adr   r3, 1f\n\t"
#endif

// d0-d31 are clobbered in VFP mode; the caller spills live FP values at the call site.
// Without NEON the VFP unit may have d0-d15 only (VFPv3-D16 and others) and no predefined
// macro tells; Clang then warns that the clobber list names the reserved d16-d31. The
// warning is silenced in that configuration only: with NEON or soft-float, Clang reports
// any reserved register in the clobber list.
#if defined(__VFP_FP__) && ! defined(__SOFTFP__)
# define BOOST_CONTEXT_INLINE_CLOBBERS_FP \
    , "d0", "d1", "d2", "d3", "d4", "d5", "d6", "d7", \
      "d8", "d9", "d10", "d11", "d12", "d13", "d14", "d15", \
      "d16", "d17", "d18", "d19", "d20", "d21", "d22", "d23", \
      "d24", "d25", "d26", "d27", "d28", "d29", "d30", "d31"
# if defined(__clang__) && ! defined(__ARM_NEON)
#  define BOOST_CONTEXT_INLINE_SILENCE_D16
# endif
#else
# define BOOST_CONTEXT_INLINE_CLOBBERS_FP
#endif

// Everything the AAPCS treats as caller-saved plus the callee-saved registers that are
// not preserved by the switch. r0, r1 and r2 are operands; r6, r7, r9 and r11 are saved
// and restored by the asm; sp is restored by the asm. An asm statement is no call: nothing
// is implied clobbered.
#define BOOST_CONTEXT_INLINE_CLOBBERS \
    "r3", "r4", "r5", "r8", "r10", "r12", "r14" \
    BOOST_CONTEXT_INLINE_CLOBBERS_FP \
    , "memory", "cc"

namespace boost {
namespace context {
namespace detail {

// Suspends the current context, resumes `to` and returns the fctx of the suspended
// context. `vp` and `fn` are updated to the values the resuming context passes.
BOOST_FORCEINLINE
void * inline_switch( fcontext_t const to, void * & vp, transfer_t (* & fn)( transfer_t) ) {
    register void * fctx __asm__("r0") = to;
    register void * vp_reg __asm__("r1") = vp;
    register transfer_t (* fn_reg)( transfer_t) __asm__("r2") = fn;
#if defined(BOOST_CONTEXT_INLINE_SILENCE_D16)
# pragma clang diagnostic push
# pragma clang diagnostic ignored "-Winline-asm"
#endif
    __asm__ __volatile__(
        BOOST_CONTEXT_INLINE_ADR_RESUME
        // lr only pads the context-data to a multiple of 8 bytes
        "push  {r3, r6, r7, r9, r11, lr}\n\t"
        "mov   r12, sp\n\t"
        "mov   sp, r0\n\t"
        "pop   {r3, r6, r7, r9, r11, lr}\n\t"
        "mov   r0, r12\n\t"
        "bx    r3\n\t"
        // align the resume label and the section for adr.w in Thumb mode
        ".p2align 2\n\t"
        "1:\n\t"
        : "+r"( fctx), "+r"( vp_reg), "+r"( fn_reg)
        :
        : BOOST_CONTEXT_INLINE_CLOBBERS);
#if defined(BOOST_CONTEXT_INLINE_SILENCE_D16)
# pragma clang diagnostic pop
#endif
    vp = vp_reg;
    fn = fn_reg;
    return fctx;
}

}}}

#undef BOOST_CONTEXT_INLINE_FRAME
#undef BOOST_CONTEXT_INLINE_ADR_RESUME
#undef BOOST_CONTEXT_INLINE_CLOBBERS_FP
#undef BOOST_CONTEXT_INLINE_SILENCE_D16
#undef BOOST_CONTEXT_INLINE_CLOBBERS

#endif // BOOST_CONTEXT_DETAIL_FCONTEXT_ARM_AAPCS_ELF_INLINE_H
