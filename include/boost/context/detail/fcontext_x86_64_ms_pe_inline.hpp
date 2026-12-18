
//          Copyright Oliver Kowalke 2026.
// Distributed under the Boost Software License, Version 1.0.
//    (See accompanying file LICENSE_1_0.txt or copy at
//          http://www.boost.org/LICENSE_1_0.txt)

#ifndef BOOST_CONTEXT_DETAIL_FCONTEXT_X86_64_MS_PE_INLINE_H
#define BOOST_CONTEXT_DETAIL_FCONTEXT_X86_64_MS_PE_INLINE_H

// jump_fcontext() and ontop_fcontext() as GNU inline assembly (x86_64, MS, PE).
// Selected with BOOST_USE_INLINE_ASM (b2: context-impl=inline-asm,
// CMake: BOOST_CONTEXT_IMPLEMENTATION=inline-asm); make_fcontext() stays in the library
// (src/fcontext.cpp) and shares the context-data layout defined here.
//
// The switch is an asm statement in the caller instead of a call into src/asm/*.S.
// It declares every register but rsp and rbp as clobbered (the resumed context may have
// changed all of them), so the compiler spills exactly what is live at the call site. On
// Windows x64 the callee-saved registers (rbx, rsi, rdi, r12-r15 and XMM6-XMM15) are
// therefore saved in the prologue of the enclosing function when live; the asm itself
// saves rbp, the FP control words and swaps the stack and fiber fields of the TEB
// (NT_TIB at gs:0x30). Windows shadow stacks (/CETCOMPAT) are not maintained by the
// switch. There is no TLS stack guard and no red zone on this ABI.
//
// Context-data. A fcontext_t addresses its lowest byte. It is placed
// BOOST_CONTEXT_INLINE_FRAME_SIZE bytes below the stack-pointer E the suspended context had
// at its asm statement:
//
//    0x00  mxcsr                  (skipped with BOOST_USE_TSX)
//    0x04  x87 control-word       (skipped with BOOST_USE_TSX)
//    0x08  rbp
//    0x10  resume address         (the `1:` label of the suspending asm statement)
//    0x18  StackBase              (TEB + 0x08)
//    0x20  StackLimit             (TEB + 0x10)
//    0x28  DeallocationStack      (TEB + 0x1478)
//    0x30  FiberData              (TEB + 0x20)
//    0x38  unused
//
// A suspended context is entered with rax = fctx of the context that left, rsi = its `vp`,
// rcx = its `fn` (0 for jump_fcontext), rbp restored and rsp == E. Every asm statement has
// this very register contract at its resume label, so a context suspended in one statement
// is resumable from any other.
//
// ontop_fcontext() resumes like jump_fcontext() and passes `fn` along in rcx. The resumed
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

#if ! ( defined(_WIN32) || defined(__CYGWIN__) ) || ! defined(__x86_64__) || \
    defined(__ILP32__) || ! ( defined(__GNUC__) || defined(__clang__) )
# error "BOOST_USE_INLINE_ASM: only x86_64 MS PE with GCC/Clang"
#endif

#if defined(__clang__)
# if __clang_major__ < 12
#  error "BOOST_USE_INLINE_ASM requires Clang >= 12"
# endif
#elif __GNUC__ < 10
# error "BOOST_USE_INLINE_ASM requires GCC >= 10"
#endif

// bytes between the stack-pointer of a suspended context and its context-data
#define BOOST_CONTEXT_INLINE_FRAME_SIZE 0x40

#define BOOST_CONTEXT_INLINE_FRAME BOOST_STRINGIZE( BOOST_CONTEXT_INLINE_FRAME_SIZE)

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
// from the one just saved for the suspended context (rax). Of MXCSR only the control bits
// 6-15 count: the exception flags 0-5 are sticky and volatile (caller-saved), so contexts
// often differ in them alone. As after a call, the resumed context gets the flags of the
// suspended one; where the control bits differ, the switch loads them together with these
// flags. The loads sit behind the jmp of the switch
// (BOOST_CONTEXT_INLINE_RESTORE_FPU_COLD), so that no branch is taken where the values
// match. r10 holds the TEB, so the comparison uses r8.
#if ! defined(BOOST_USE_TSX)
# define BOOST_CONTEXT_INLINE_SAVE_FPU \
    "stmxcsr  (%%rsp)\n\t" \
    "fnstcw   0x4(%%rsp)\n\t"
# define BOOST_CONTEXT_INLINE_RESTORE_FPU \
    "movl     (%%rax), %%r8d\n\t" \
    "xorl     (%%rsp), %%r8d\n\t" \
    "testl    $0xffc0, %%r8d\n\t" \
    "jne      3f\n" \
    "4:\n\t" \
    "movzwl   0x4(%%rsp), %%r8d\n\t" \
    "cmpw     %%r8w, 0x4(%%rax)\n\t" \
    "jne      5f\n" \
    "6:\n\t"
# define BOOST_CONTEXT_INLINE_RESTORE_FPU_COLD \
    "3:\n\t" \
    "andl     $0x3f, %%r8d\n\t" \
    "je       7f\n\t" \
    "xorl     %%r8d, (%%rsp)\n" \
    "7:\n\t" \
    "ldmxcsr  (%%rsp)\n\t" \
    "jmp      4b\n" \
    "5:\n\t" \
    "fldcw    0x4(%%rsp)\n\t" \
    "jmp      6b\n"
#else
# define BOOST_CONTEXT_INLINE_SAVE_FPU
# define BOOST_CONTEXT_INLINE_RESTORE_FPU
# define BOOST_CONTEXT_INLINE_RESTORE_FPU_COLD
#endif

// Everything the Win64 ABI does not guarantee preserved across the switch except rbp
// (restored by the asm), rsp and the operand registers rax, rcx, rsi and rdi. The
// callee-saved XMM6-XMM15, rbx, r12-r15 (and the operand registers rsi/rdi) are saved by
// the compiler in the prologue of the enclosing function when live. An asm statement is
// no call: nothing is implied clobbered.
//
// Registers of ISA extensions (APX r16-r31, AVX-512 xmm16-xmm31 and k0-k7, MMX) are
// clobbered whenever the compiler may allocate them. GCC rejects a clobber of a register
// that the flags of the translation unit do not enable, so it gets them only if the whole
// translation unit enables the extension (GCC defines no macro for -mapx-features=egpr
// without -mapxf). Clang accepts them regardless (r16-r31 from Clang 19 on) and lists them
// unconditionally, which also covers functions whose target attribute enables an
// extension. With GCC such a function must not inline the switch.
#if defined(__APX_F__) || ( defined(__clang__) && ( __clang_major__ >= 19) )
# define BOOST_CONTEXT_INLINE_CLOBBERS_APX \
    , "r16", "r17", "r18", "r19", "r20", "r21", "r22", "r23", \
      "r24", "r25", "r26", "r27", "r28", "r29", "r30", "r31"
#else
# define BOOST_CONTEXT_INLINE_CLOBBERS_APX
#endif

#if defined(__AVX512F__) || defined(__clang__)
# define BOOST_CONTEXT_INLINE_CLOBBERS_AVX512 \
    , "xmm16", "xmm17", "xmm18", "xmm19", "xmm20", "xmm21", "xmm22", "xmm23", \
      "xmm24", "xmm25", "xmm26", "xmm27", "xmm28", "xmm29", "xmm30", "xmm31", \
      "k0", "k1", "k2", "k3", "k4", "k5", "k6", "k7"
#else
# define BOOST_CONTEXT_INLINE_CLOBBERS_AVX512
#endif

// x87 and MMX registers share the physical register stack
#if defined(__MMX__) || defined(__clang__)
# define BOOST_CONTEXT_INLINE_CLOBBERS_MMX \
    , "mm0", "mm1", "mm2", "mm3", "mm4", "mm5", "mm6", "mm7"
#else
# define BOOST_CONTEXT_INLINE_CLOBBERS_MMX
#endif

// GCC records a clobber of xmm0-xmm15 in the widest mode of the register, 256 bit with AVX
// (512 bit with AVX-512), so that the upper halves of the YMM registers are dirty for it
// behind the asm statement: from -O2 on it inserts a vzeroupper before the next call or
// return, which would abort the RTM transaction that a switch with BOOST_USE_TSX may run
// in. As 128 bit outputs of the asm statement these registers are just as dead behind it,
// and GCC inserts nothing; it saves XMM6-XMM15 in the prologue all the same.
#if defined(BOOST_USE_TSX) && defined(__AVX__) && ! defined(__clang__)
# define BOOST_CONTEXT_INLINE_CLOBBERS_XMM
# define BOOST_CONTEXT_INLINE_XMM_REGISTERS \
    typedef float boost_context_xmm __attribute__(( vector_size( 16) )); \
    register boost_context_xmm xmm0 __asm__( "xmm0"), xmm1 __asm__( "xmm1"), \
        xmm2 __asm__( "xmm2"), xmm3 __asm__( "xmm3"), xmm4 __asm__( "xmm4"), \
        xmm5 __asm__( "xmm5"), xmm6 __asm__( "xmm6"), xmm7 __asm__( "xmm7"), \
        xmm8 __asm__( "xmm8"), xmm9 __asm__( "xmm9"), xmm10 __asm__( "xmm10"), \
        xmm11 __asm__( "xmm11"), xmm12 __asm__( "xmm12"), xmm13 __asm__( "xmm13"), \
        xmm14 __asm__( "xmm14"), xmm15 __asm__( "xmm15");
# define BOOST_CONTEXT_INLINE_XMM_OUTPUTS \
    , "=x"( xmm0), "=x"( xmm1), "=x"( xmm2), "=x"( xmm3), "=x"( xmm4), "=x"( xmm5), \
      "=x"( xmm6), "=x"( xmm7), "=x"( xmm8), "=x"( xmm9), "=x"( xmm10), "=x"( xmm11), \
      "=x"( xmm12), "=x"( xmm13), "=x"( xmm14), "=x"( xmm15)
#else
# define BOOST_CONTEXT_INLINE_CLOBBERS_XMM \
    , "xmm0", "xmm1", "xmm2", "xmm3", "xmm4", "xmm5", "xmm6", "xmm7", \
    "xmm8", "xmm9", "xmm10", "xmm11", "xmm12", "xmm13", "xmm14", "xmm15"
# define BOOST_CONTEXT_INLINE_XMM_REGISTERS
# define BOOST_CONTEXT_INLINE_XMM_OUTPUTS
#endif

#define BOOST_CONTEXT_INLINE_CLOBBERS \
    "rbx", "rdx", "r8", "r9", "r10", "r11", "r12", "r13", "r14", "r15" \
    BOOST_CONTEXT_INLINE_CLOBBERS_APX \
    BOOST_CONTEXT_INLINE_CLOBBERS_XMM \
    BOOST_CONTEXT_INLINE_CLOBBERS_AVX512 \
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
        "leaq  -" BOOST_CONTEXT_INLINE_FRAME "(%%rsp), %%rsp\n\t"
        "leaq  1f(%%rip), %%r8\n\t"
        "movq  %%r8, 0x10(%%rsp)\n\t"
        BOOST_CONTEXT_INLINE_SAVE_FPU
        "movq  %%rbp, 0x8(%%rsp)\n\t"
        // TEB fields of the current context
        "movq  %%gs:0x30, %%r10\n\t"
        "movq  0x8(%%r10), %%r8\n\t"     "movq  %%r8, 0x18(%%rsp)\n\t"
        "movq  0x10(%%r10), %%r8\n\t"    "movq  %%r8, 0x20(%%rsp)\n\t"
        "movq  0x1478(%%r10), %%r8\n\t"  "movq  %%r8, 0x28(%%rsp)\n\t"
        "movq  0x20(%%r10), %%r8\n\t"    "movq  %%r8, 0x30(%%rsp)\n\t"
        // fcontext_t of the suspended context
        "movq  %%rsp, %%rax\n\t"
        // switch to the target
        "movq  %%rdi, %%rsp\n\t"
        BOOST_CONTEXT_INLINE_RESTORE_FPU
        // TEB fields of the target
        "movq  0x18(%%rsp), %%r8\n\t"    "movq  %%r8, 0x8(%%r10)\n\t"
        "movq  0x20(%%rsp), %%r8\n\t"    "movq  %%r8, 0x10(%%r10)\n\t"
        "movq  0x28(%%rsp), %%r8\n\t"    "movq  %%r8, 0x1478(%%r10)\n\t"
        "movq  0x30(%%rsp), %%r8\n\t"    "movq  %%r8, 0x20(%%r10)\n\t"
        "movq  0x8(%%rsp), %%rbp\n\t"
        "movq  0x10(%%rsp), %%r8\n\t"
        "leaq  " BOOST_CONTEXT_INLINE_FRAME "(%%rsp), %%rsp\n\t"
        "jmp   *%%r8\n"
        // loads of MXCSR and of the x87 control-word, reached only where they differ
        BOOST_CONTEXT_INLINE_RESTORE_FPU_COLD
        "1:\n\t"
        : "=a"( fctx), "+S"( vp), "+D"( target), "+c"( fn) BOOST_CONTEXT_INLINE_XMM_OUTPUTS
        :
        : BOOST_CONTEXT_INLINE_CLOBBERS);
    return fctx;
}

}}}

#undef BOOST_CONTEXT_INLINE_FRAME
#undef BOOST_CONTEXT_INLINE_VZEROUPPER
#undef BOOST_CONTEXT_INLINE_SAVE_FPU
#undef BOOST_CONTEXT_INLINE_RESTORE_FPU
#undef BOOST_CONTEXT_INLINE_RESTORE_FPU_COLD
#undef BOOST_CONTEXT_INLINE_CLOBBERS_APX
#undef BOOST_CONTEXT_INLINE_CLOBBERS_XMM
#undef BOOST_CONTEXT_INLINE_XMM_REGISTERS
#undef BOOST_CONTEXT_INLINE_XMM_OUTPUTS
#undef BOOST_CONTEXT_INLINE_CLOBBERS_AVX512
#undef BOOST_CONTEXT_INLINE_CLOBBERS_MMX
#undef BOOST_CONTEXT_INLINE_CLOBBERS

#endif // BOOST_CONTEXT_DETAIL_FCONTEXT_X86_64_MS_PE_INLINE_H
