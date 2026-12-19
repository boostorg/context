
//          Copyright Oliver Kowalke 2026.
// Distributed under the Boost Software License, Version 1.0.
//    (See accompanying file LICENSE_1_0.txt or copy at
//          http://www.boost.org/LICENSE_1_0.txt)

#ifndef BOOST_CONTEXT_DETAIL_FCONTEXT_ARM64_AAPCS_ELF_INLINE_H
#define BOOST_CONTEXT_DETAIL_FCONTEXT_ARM64_AAPCS_ELF_INLINE_H

// jump_fcontext() and ontop_fcontext() as GNU inline assembly (arm64, AAPCS64, ELF).
// Selected with BOOST_USE_INLINE_ASM (b2: context-impl=inline-asm,
// CMake: BOOST_CONTEXT_IMPLEMENTATION=inline-asm); make_fcontext() stays in the library
// (src/fcontext.cpp) and shares the context-data layout defined here.
//
// The switch is an asm statement in the caller instead of a call into src/asm/*.S.
// x0, x1 and x2 carry the switch contract; x19 and x29 are saved and restored explicitly;
// every other register except sp, x0-x2, x19 and x29 is declared clobbered (the resumed
// context may have changed all of them), so the compiler spills exactly what is live at
// the call site. x19 is restored instead of clobbered because Clang uses it as base
// pointer in functions with a variable-sized object and an over-aligned local, SVE stack
// objects or a large frame: the compiler does not preserve a reserved register that an
// asm statement clobbers.
//
// Context-data. A fcontext_t addresses its lowest byte. It is placed
// BOOST_CONTEXT_INLINE_FRAME_SIZE bytes below the stack-pointer E the suspended context had
// at its asm statement:
//
//    0x00  x29
//    0x08  resume address         (the `1:` label of the suspending asm statement)
//    0x10  x19
//    0x18  unused                 (keeps the stack-pointer 16 byte aligned)
//
// A suspended context is entered with x0 = fctx of the context that left, x1 = its `vp`,
// x2 = its `fn` (0 for jump_fcontext), x19 and x29 restored and sp == E. Every asm
// statement has this very register contract at its resume label, so a context suspended
// in one statement is resumable from any other.
//
// ontop_fcontext() resumes like jump_fcontext() and passes `fn` along in x2. The resumed
// context calls `fn` itself directly behind its asm statement and returns the result in
// place of the transfer_t it was resumed with. `fn` thus runs on the target stack as an
// ordinary call from compiler generated code: an exception it throws (resume_with(),
// forced_unwind of ~fiber()) unwinds through the call frames of the target, and the asm
// statements need no unwind information. A debugger or profiler that interrupts the
// context inside the few instructions of the asm statement can not unwind it.
//
// x18 is the platform register: it is omitted from the clobber list on Android and Fuchsia
// where it is reserved, and clobbered on other AArch64 ELF targets where it is a temporary.
// With BTI enabled the resume label is a jump landing pad (hint #36, bti j), as it is
// entered with `br`; the library trampoline has the same landing pad.
// When __ARM_FEATURE_SVE is defined the SVE predicate registers p0-p15 are clobbered.
//
// Guarded Control Stack (GCS) is not maintained by the inline switch. GCC 16 and Clang 23
// define __ARM_FEATURE_GCS_DEFAULT for -mbranch-protection=standard; compilation is
// allowed, but GCS must stay disabled at runtime (the glibc default is
// glibc.cpu.aarch64_gcs=0).

#include <boost/config.hpp>

// needs transfer_t, which fcontext.hpp defines before it includes this header
#if ! defined(BOOST_CONTEXT_DETAIL_FCONTEXT_H)
# error "include <boost/context/detail/fcontext.hpp> instead"
#endif

#if ! defined(__aarch64__) || defined(__ILP32__) || ! defined(__ELF__) || \
    ! ( defined(__GNUC__) || defined(__clang__) )
# error "BOOST_USE_INLINE_ASM: only arm64 AAPCS ELF with GCC/Clang"
#endif

#if defined(__clang__)
# if __clang_major__ < 12
#  error "BOOST_USE_INLINE_ASM requires Clang >= 12"
# endif
#elif __GNUC__ < 10
# error "BOOST_USE_INLINE_ASM requires GCC >= 10"
#endif

// the shadow call stack is not maintained by the inline switch
#if defined(__clang__) && defined(__has_feature)
# if __has_feature(shadow_call_stack)
#  error "BOOST_USE_INLINE_ASM: shadow call stack unsupported; use context-impl=fcontext"
# endif
#endif

// GCS is not maintained by the inline switch; it must remain disabled at runtime
#if defined(__ARM_FEATURE_GCS_DEFAULT)
// nothing to do at compile time; see the comment above
#endif

// bytes between the stack-pointer of a suspended context and its context-data
#define BOOST_CONTEXT_INLINE_FRAME_SIZE 32

#define BOOST_CONTEXT_INLINE_FRAME BOOST_STRINGIZE( BOOST_CONTEXT_INLINE_FRAME_SIZE)

// indirect jump target with BTI
#if defined(__ARM_FEATURE_BTI_DEFAULT) && ( __ARM_FEATURE_BTI_DEFAULT == 1)
# define BOOST_CONTEXT_INLINE_BTI "hint #36\n\t"
#else
# define BOOST_CONTEXT_INLINE_BTI
#endif

// x18 is reserved on Android and Fuchsia
#if defined(__ANDROID__) || defined(__Fuchsia__)
# define BOOST_CONTEXT_INLINE_CLOBBERS_X18
#else
# define BOOST_CONTEXT_INLINE_CLOBBERS_X18 , "x18"
#endif

#if defined(__ARM_FEATURE_SVE)
# define BOOST_CONTEXT_INLINE_CLOBBERS_SVE \
    , "p0", "p1", "p2", "p3", "p4", "p5", "p6", "p7", \
      "p8", "p9", "p10", "p11", "p12", "p13", "p14", "p15"
#else
# define BOOST_CONTEXT_INLINE_CLOBBERS_SVE
#endif

// Everything the AAPCS64 treats as caller-saved plus the callee-saved registers that are
// not preserved by the switch. x0, x1 and x2 are operands; x19 and x29 are saved and
// restored by the asm; sp is restored by the asm. An asm statement is no call: nothing is
// implied clobbered.
#define BOOST_CONTEXT_INLINE_CLOBBERS \
    "x3", "x4", "x5", "x6", "x7", "x8", "x9", "x10", "x11", "x12", "x13", "x14", \
    "x15", "x16", "x17" \
    BOOST_CONTEXT_INLINE_CLOBBERS_X18 \
    , "x20", "x21", "x22", "x23", "x24", "x25", "x26", "x27", "x28", "x30", \
    "v0", "v1", "v2", "v3", "v4", "v5", "v6", "v7", \
    "v8", "v9", "v10", "v11", "v12", "v13", "v14", "v15", \
    "v16", "v17", "v18", "v19", "v20", "v21", "v22", "v23", \
    "v24", "v25", "v26", "v27", "v28", "v29", "v30", "v31" \
    BOOST_CONTEXT_INLINE_CLOBBERS_SVE \
    , "memory", "cc"

namespace boost {
namespace context {
namespace detail {

// Suspends the current context, resumes `to` and returns the fctx of the suspended
// context. `vp` and `fn` are updated to the values the resuming context passes.
BOOST_FORCEINLINE
void * inline_switch( fcontext_t const to, void * & vp, transfer_t (* & fn)( transfer_t) ) {
    register void * fctx __asm__("x0") = to;
    register void * vp_reg __asm__("x1") = vp;
    register transfer_t (* fn_reg)( transfer_t) __asm__("x2") = fn;
    __asm__ __volatile__(
        // context-data below the stack-pointer of the current context
        "adr  x16, 1f\n\t"
        "stp  x29, x16, [sp, #-" BOOST_CONTEXT_INLINE_FRAME "]!\n\t"
        "str  x19, [sp, #16]\n\t"
        "mov  x15, sp\n\t"
        "mov  sp, x0\n\t"
        "ldr  x19, [sp, #16]\n\t"
        "ldp  x29, x16, [sp], #" BOOST_CONTEXT_INLINE_FRAME "\n\t"
        "mov  x0, x15\n\t"
        "br   x16\n"
        "1:\n\t"
        BOOST_CONTEXT_INLINE_BTI
        : "+r"( fctx), "+r"( vp_reg), "+r"( fn_reg)
        :
        : BOOST_CONTEXT_INLINE_CLOBBERS);
    vp = vp_reg;
    fn = fn_reg;
    return fctx;
}

}}}

#undef BOOST_CONTEXT_INLINE_FRAME
#undef BOOST_CONTEXT_INLINE_BTI
#undef BOOST_CONTEXT_INLINE_CLOBBERS_X18
#undef BOOST_CONTEXT_INLINE_CLOBBERS_SVE
#undef BOOST_CONTEXT_INLINE_CLOBBERS

#endif // BOOST_CONTEXT_DETAIL_FCONTEXT_ARM64_AAPCS_ELF_INLINE_H
