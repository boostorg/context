
//          Copyright 2026.
// Distributed under the Boost Software License, Version 1.0.
//    (See accompanying file LICENSE_1_0.txt or copy at
//          http://www.boost.org/LICENSE_1_0.txt)

#ifndef BOOST_CONTEXT_DETAIL_FCONTEXT_SPARC64_SYSV_ELF_INLINE_H
#define BOOST_CONTEXT_DETAIL_FCONTEXT_SPARC64_SYSV_ELF_INLINE_H

// jump_fcontext() and ontop_fcontext() as GNU inline assembly (sparc64, SysV, ELF).
// Selected with BOOST_USE_INLINE_ASM (b2: context-impl=inline-asm,
// CMake: BOOST_CONTEXT_IMPLEMENTATION=inline-asm); make_fcontext() stays in the library
// (src/fcontext.cpp) and shares the context-data layout defined here.
//
// The switch is an asm statement in the caller instead of a call into src/asm/*.S.
// o0, o1 and o2 carry the switch contract; fp, i7 and l7 are saved and restored
// explicitly; every other register except sp and the global registers g6 and g7 is declared
// clobbered (the resumed context may have changed all of them), so the compiler spills
// exactly what is live at the call site. `flushw` spills all other register windows to
// the stack; the current window's locals and ins are compiler-spilled through the
// clobber list. l7 is saved by design, not because it would be a reserved PIC register
// (on Linux GCC and Clang allocate it freely and accept it as a clobber, also with -fPIC):
// the compiler can keep one value in it across the switch for one store and one load.
//
// Context-data. The asm statement pushes a frame of BOOST_CONTEXT_INLINE_FRAME_SIZE bytes
// below the stack-pointer of the suspending function and keeps the context-data in it; a
// fcontext_t is the biased stack-pointer of that frame. Its first 128 bytes are the register
// save area the ABI requires at every stack-pointer, the context-data follows at offsets
// 128 to 159 (address = fctx + 2047 + offset):
//
//    128  fp
//    136  i7
//    144  resume address         (the `1:` label of the suspending asm statement)
//    152  l7
//
// The argument slots of the frame of the suspending function can not hold the context-data:
// the ABI requires them only in frames that make calls, and Clang leaves them out of a frame
// without calls, where sp + 2047 + 128 is the register save area of the caller.
//
// A suspended context is resumed at its resume address with o0 = fctx of the context that
// left, o1 = its `vp`, o2 = its `fn` (0 for jump_fcontext), fp, i7 and l7 restored and
// sp == its fctx + BOOST_CONTEXT_INLINE_FRAME_SIZE: the resuming switch releases the frame of
// the context-data in the delay slot of its jump, when it has read the frame. Every asm
// statement has this very register contract at its resume label, so a context suspended in
// one statement is resumable from any other.
//
// ontop_fcontext() resumes like jump_fcontext() and passes `fn` along in o2. The resumed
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

#if ! defined(__sparc__) || ! defined(__arch64__) || ! defined(__ELF__) || \
    ! ( defined(__GNUC__) || defined(__clang__) )
# error "BOOST_USE_INLINE_ASM: only sparc64 SysV ELF with GCC/Clang"
#endif

// Clang before 15 binds a 64-bit value in a register operand to the 32-bit register class
// and loads only its low word into o0-o2 (ld instead of ldx).
#if defined(__clang__)
# if __clang_major__ < 15
#  error "BOOST_USE_INLINE_ASM requires Clang >= 15 on sparc64"
# endif
#elif __GNUC__ < 10
# error "BOOST_USE_INLINE_ASM requires GCC >= 10"
#endif

// size of the frame of the context-data below the stack-pointer of the suspending function:
// register save area and argument slots, as in any frame that makes calls
#define BOOST_CONTEXT_INLINE_FRAME_SIZE 176
#define BOOST_CONTEXT_INLINE_FRAME BOOST_STRINGIZE( BOOST_CONTEXT_INLINE_FRAME_SIZE)

// Everything the SysV ABI treats as caller-saved plus the callee-saved registers that are
// not preserved by the switch. o0, o1 and o2 are operands, sp is switched, fp, i7 and l7
// are restored by the asm; g6 and g7 are reserved for the system and never touched. g5 is
// no system register in the 64-bit ABI: GCC and Clang allocate it like g1. An asm
// statement is no call: nothing is implied clobbered.
#if defined(__clang__)
// The double-precision registers f32, f34, ..., f62 are outputs of the asm statement:
// LLVM maps a clobber to a register by the register's own name (d16-d31 for these) and
// silently ignores "f32"-"f62" clobbers.
# define BOOST_CONTEXT_INLINE_CLOBBERS_FP \
    , "f0", "f1", "f2", "f3", "f4", "f5", "f6", "f7", \
      "f8", "f9", "f10", "f11", "f12", "f13", "f14", "f15", \
      "f16", "f17", "f18", "f19", "f20", "f21", "f22", "f23", \
      "f24", "f25", "f26", "f27", "f28", "f29", "f30", "f31"
#else
# define BOOST_CONTEXT_INLINE_CLOBBERS_FP \
    , "f0", "f1", "f2", "f3", "f4", "f5", "f6", "f7", \
      "f8", "f9", "f10", "f11", "f12", "f13", "f14", "f15", \
      "f16", "f17", "f18", "f19", "f20", "f21", "f22", "f23", \
      "f24", "f25", "f26", "f27", "f28", "f29", "f30", "f31", \
      "f32", "f33", "f34", "f35", "f36", "f37", "f38", "f39", \
      "f40", "f41", "f42", "f43", "f44", "f45", "f46", "f47", \
      "f48", "f49", "f50", "f51", "f52", "f53", "f54", "f55", \
      "f56", "f57", "f58", "f59", "f60", "f61", "f62"
#endif

// Clang knows the names fcc0-fcc3 from version 22 on. Older versions need no such clobber:
// LLVM glues every floating-point compare to the branch or select that reads fcc0, so no
// floating-point condition code is live across an asm statement.
#if defined(__clang__) && ( __clang_major__ < 22)
# define BOOST_CONTEXT_INLINE_CLOBBERS_FCC
#else
# define BOOST_CONTEXT_INLINE_CLOBBERS_FCC , "fcc0", "fcc1", "fcc2", "fcc3"
#endif

#define BOOST_CONTEXT_INLINE_CLOBBERS \
    "g1", "g2", "g3", "g4", "g5", "o3", "o4", "o5", "o7", \
    "l0", "l1", "l2", "l3", "l4", "l5", "l6", \
    "i0", "i1", "i2", "i3", "i4", "i5" \
    BOOST_CONTEXT_INLINE_CLOBBERS_FP \
    BOOST_CONTEXT_INLINE_CLOBBERS_FCC \
    , "memory", "cc"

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
    register void * fctx __asm__("o0") = to;
    register void * vp_reg __asm__("o1") = vp_in;
    register transfer_t (* fn_reg)( transfer_t) __asm__("o2") = fn_in;
#if defined(__clang__)
    // what the other context left in the upper double-precision registers
    register double f32 __asm__("f32"); register double f34 __asm__("f34");
    register double f36 __asm__("f36"); register double f38 __asm__("f38");
    register double f40 __asm__("f40"); register double f42 __asm__("f42");
    register double f44 __asm__("f44"); register double f46 __asm__("f46");
    register double f48 __asm__("f48"); register double f50 __asm__("f50");
    register double f52 __asm__("f52"); register double f54 __asm__("f54");
    register double f56 __asm__("f56"); register double f58 __asm__("f58");
    register double f60 __asm__("f60"); register double f62 __asm__("f62");
#endif
    __asm__ __volatile__(
        // spill all other register windows to their stacks
        "flushw\n\t"
        // frame of the context-data below the stack-pointer
        "add   %%sp, -" BOOST_CONTEXT_INLINE_FRAME ", %%sp\n\t"
        // resume address of the suspended context
        "2:\n\t"
        "rd    %%pc, %%g1\n\t"
        "add   %%g1, 1f-2b, %%g1\n\t"
        "stx   %%fp, [%%sp + 2047 + 128]\n\t"
        "stx   %%i7, [%%sp + 2047 + 136]\n\t"
        "stx   %%g1, [%%sp + 2047 + 144]\n\t"
        "stx   %%l7, [%%sp + 2047 + 152]\n\t"
        // fcontext_t of the suspended context
        "mov   %%o0, %%g1\n\t"
        "mov   %%sp, %%o0\n\t"
        // switch to the target; its resume address first, the jump waits for nothing else
        "mov   %%g1, %%sp\n\t"
        "ldx   [%%sp + 2047 + 144], %%g1\n\t"
        "ldx   [%%sp + 2047 + 128], %%fp\n\t"
        "ldx   [%%sp + 2047 + 136], %%i7\n\t"
        "ldx   [%%sp + 2047 + 152], %%l7\n\t"
        // the delay slot releases the frame of the context-data of the target, which has
        // been read completely by then
        "jmp   %%g1\n\t"
        " add  %%sp, " BOOST_CONTEXT_INLINE_FRAME ", %%sp\n"
        "1:\n\t"
        : "+r"( fctx), "+r"( vp_reg), "+r"( fn_reg)
#if defined(__clang__)
          , "=e"( f32), "=e"( f34), "=e"( f36), "=e"( f38), "=e"( f40), "=e"( f42), "=e"( f44)
          , "=e"( f46), "=e"( f48), "=e"( f50), "=e"( f52), "=e"( f54), "=e"( f56), "=e"( f58)
          , "=e"( f60), "=e"( f62)
#endif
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
#undef BOOST_CONTEXT_INLINE_CLOBBERS_FCC
#undef BOOST_CONTEXT_INLINE_CLOBBERS

#endif // BOOST_CONTEXT_DETAIL_FCONTEXT_SPARC64_SYSV_ELF_INLINE_H
