
//          Copyright Oliver Kowalke 2026.
// Distributed under the Boost Software License, Version 1.0.
//    (See accompanying file LICENSE_1_0.txt or copy at
//          http://www.boost.org/LICENSE_1_0.txt)

#ifndef BOOST_CONTEXT_DETAIL_FCONTEXT_MIPS64_N64_ELF_INLINE_H
#define BOOST_CONTEXT_DETAIL_FCONTEXT_MIPS64_N64_ELF_INLINE_H

// jump_fcontext() and ontop_fcontext() as GNU inline assembly (mips64, n64, ELF).
// Selected with BOOST_USE_INLINE_ASM (b2: context-impl=inline-asm,
// CMake: BOOST_CONTEXT_IMPLEMENTATION=inline-asm); make_fcontext() stays in the library
// (src/fcontext.cpp) and shares the context-data layout defined here.
//
// The switch is an asm statement in the caller instead of a call into src/asm/*.S.
// $4, $5 and $6 carry the switch contract; $23, $28 and $30 are saved and restored
// explicitly; every other register except $0, $26, $27 and $29 is declared clobbered (the
// resumed context may have changed all of them), so the compiler spills exactly what is
// live at the call site. $28 is restored because the resumed context may run code of
// another module with another global pointer; GCC rejects $28 and, with a frame pointer,
// $30 as asm clobbers. Clang uses $23 as base pointer in a function that realigns the
// stack and has a variable-sized object; a register reserved that way is not preserved
// if it is declared clobbered.
//
// Context-data. A fcontext_t addresses its lowest byte. It is placed
// BOOST_CONTEXT_INLINE_FRAME_SIZE bytes below the stack-pointer E the suspended context had
// at its asm statement:
//
//    0x00  $30 (frame pointer)
//    0x08  $28 (global pointer)
//    0x10  resume address         (the `1:` label of the suspending asm statement)
//    0x18  $23 (base pointer of Clang)
//
// A suspended context is entered with $4 = fctx of the context that left, $5 = its `vp`,
// $6 = its `fn` (0 for jump_fcontext), $23, $28 and $30 restored and $29 == E. Every
// asm statement has this very register contract at its resume label, so a context
// suspended in one statement is resumable from any other.
//
// ontop_fcontext() resumes like jump_fcontext() and passes `fn` along in $6. The resumed
// context calls `fn` itself directly behind its asm statement and returns the result in
// place of the transfer_t it was resumed with. `fn` thus runs on the target stack as an
// ordinary call from compiler generated code: an exception it throws (resume_with(),
// forced_unwind of ~fiber()) unwinds through the call frames of the target, and the asm
// statements need no unwind information. A debugger or profiler that interrupts the
// context inside the few instructions of the asm statement can not unwind it.
//
// The statement is assembled with .set noreorder and .set nomacro: both delay slots are
// filled explicitly, no instruction uses a register loaded by the instruction before it
// (MIPS I load delay slot), and the resume address is computed PC-relatively from bal, so
// neither $28 nor a relocation is needed. MIPS16 can not encode the statement; microMIPS
// would need the ISA mode bit in every resume address. Both are rejected. The check below
// sees only the mode of the translation unit: a function with the mips16 or micromips
// attribute must not switch either. GCC does not inline the statement into such a
// function; Clang does and assembles it as microMIPS code that resumes at a wrong address.

#include <boost/config.hpp>

// needs transfer_t, which fcontext.hpp defines before it includes this header
#if ! defined(BOOST_CONTEXT_DETAIL_FCONTEXT_H)
# error "include <boost/context/detail/fcontext.hpp> instead"
#endif

#if ! defined(__mips__) || ! defined(_ABI64) || ( _MIPS_SIM != _ABI64) || \
    ! defined(__ELF__) || ! ( defined(__GNUC__) || defined(__clang__) )
# error "BOOST_USE_INLINE_ASM: only mips64 n64 ELF with GCC/Clang"
#endif

#if defined(__mips16) || defined(__mips_micromips)
# error "BOOST_USE_INLINE_ASM does not support MIPS16 or microMIPS; use context-impl=fcontext"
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

// bytes from the label 2: to the resume label 1: of the asm statement
#define BOOST_CONTEXT_INLINE_RESUME "40"

// The resume address is the return address of bal plus BOOST_CONTEXT_INLINE_RESUME. GAS
// inserts errata workarounds also under .set noreorder (-mfix-loongson2f-jump puts three
// instructions in front of jr), so a context would resume in the middle of the statement;
// GAS therefore checks the distance. The integrated assembler of Clang can not evaluate
// the label difference in every mode (Clang 14 never, Clang 23 not with -S or
// -save-temps) and inserts no such instructions.
#if defined(__clang__)
# define BOOST_CONTEXT_INLINE_CHECK_RESUME
#else
# define BOOST_CONTEXT_INLINE_CHECK_RESUME \
    ".if ( 1b - 2b) != " BOOST_CONTEXT_INLINE_RESUME "\n\t" \
    ".error \"BOOST_USE_INLINE_ASM: instructions inserted into the context switch\"\n\t" \
    ".endif\n\t"
#endif

// release 6 removed hi/lo and the FP condition codes
#if defined(__mips_isa_rev) && ( __mips_isa_rev >= 6)
# define BOOST_CONTEXT_INLINE_CLOBBERS_HILO
#else
# define BOOST_CONTEXT_INLINE_CLOBBERS_HILO , "hi", "lo"
#endif

#if defined(__mips_dsp)
# define BOOST_CONTEXT_INLINE_CLOBBERS_DSP \
    , "$ac1hi", "$ac1lo", "$ac2hi", "$ac2lo", "$ac3hi", "$ac3lo"
#else
# define BOOST_CONTEXT_INLINE_CLOBBERS_DSP
#endif

// $f0-$f31 with a hard-float ABI (with MSA they are the low halves of $w0-$w31; the
// clobber covers the whole register). GCC accepts $fcc1-$fcc7 only on ISAs with eight
// condition codes (MIPS IV, MIPS32/MIPS64 before release 6); Clang defines __mips as
// 32/64 for every ISA level and accepts all eight names.
#if defined(__mips_hard_float)
# define BOOST_CONTEXT_INLINE_CLOBBERS_FP \
    , "$f0", "$f1", "$f2", "$f3", "$f4", "$f5", "$f6", "$f7", \
      "$f8", "$f9", "$f10", "$f11", "$f12", "$f13", "$f14", "$f15", \
      "$f16", "$f17", "$f18", "$f19", "$f20", "$f21", "$f22", "$f23", \
      "$f24", "$f25", "$f26", "$f27", "$f28", "$f29", "$f30", "$f31"
# if defined(__mips_isa_rev) && ( __mips_isa_rev >= 6)
#  define BOOST_CONTEXT_INLINE_CLOBBERS_FCC
# elif ( __mips == 4) || ( __mips == 32) || ( __mips == 64)
#  define BOOST_CONTEXT_INLINE_CLOBBERS_FCC \
    , "$fcc0", "$fcc1", "$fcc2", "$fcc3", "$fcc4", "$fcc5", "$fcc6", "$fcc7"
# else
#  define BOOST_CONTEXT_INLINE_CLOBBERS_FCC , "$fcc0"
# endif
#else
# define BOOST_CONTEXT_INLINE_CLOBBERS_FP
# define BOOST_CONTEXT_INLINE_CLOBBERS_FCC
#endif

// Everything the n64 ABI treats as caller-saved plus the callee-saved registers that are
// not preserved by the switch. $4, $5 and $6 are operands, $29 is restored by the asm, $23,
// $28 and $30 are saved and restored by the asm; $0, $26 and $27 are never written. An asm
// statement is no call: nothing is implied clobbered.
#define BOOST_CONTEXT_INLINE_CLOBBERS \
    "$1", "$2", "$3", "$7", "$8", "$9", "$10", "$11", "$12", "$13", "$14", "$15", \
    "$16", "$17", "$18", "$19", "$20", "$21", "$22", "$24", "$25", "$31" \
    BOOST_CONTEXT_INLINE_CLOBBERS_HILO \
    BOOST_CONTEXT_INLINE_CLOBBERS_DSP \
    BOOST_CONTEXT_INLINE_CLOBBERS_FP \
    BOOST_CONTEXT_INLINE_CLOBBERS_FCC \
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
    register void * fctx __asm__("$4") = to;
    register void * vp_reg __asm__("$5") = vp_in;
    register transfer_t (* fn_reg)( transfer_t) __asm__("$6") = fn_in;
    __asm__ __volatile__(
        ".set  push\n\t"
        ".set  noreorder\n\t"
        ".set  nomacro\n\t"
        // context-data below the stack-pointer of the current context
        "daddiu $29, $29, -" BOOST_CONTEXT_INLINE_FRAME "\n\t"
        // resume address of the target first: jr depends on nothing but this load
        "ld    $24, 16($4)\n\t"
        "sd    $23, 24($29)\n\t"
        // $31 = address of 2:, the delay slot saves $30
        "bal   2f\n\t"
        " sd   $30, 0($29)\n"
        "2:\n\t"
        // resume address of the suspended context
        "daddiu $25, $31, " BOOST_CONTEXT_INLINE_RESUME "\n\t"
        "sd    $28, 8($29)\n\t"
        "sd    $25, 16($29)\n\t"
        // registers of the target; no loaded register is used by the next instruction
        "ld    $30, 0($4)\n\t"
        "ld    $28, 8($4)\n\t"
        "ld    $23, 24($4)\n\t"
        // $29 moves to the target stack only after its context-data has been read: a
        // signal handler may overwrite the context-data from then on
        "move  $25, $29\n\t"
        "daddiu $29, $4, " BOOST_CONTEXT_INLINE_FRAME "\n\t"
        // the delay slot passes the fcontext_t of the suspended context
        "jr    $24\n\t"
        " move $4, $25\n"
        "1:\n\t"
        BOOST_CONTEXT_INLINE_CHECK_RESUME
        ".set  pop"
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
#undef BOOST_CONTEXT_INLINE_RESUME
#undef BOOST_CONTEXT_INLINE_CHECK_RESUME
#undef BOOST_CONTEXT_INLINE_CLOBBERS_HILO
#undef BOOST_CONTEXT_INLINE_CLOBBERS_DSP
#undef BOOST_CONTEXT_INLINE_CLOBBERS_FP
#undef BOOST_CONTEXT_INLINE_CLOBBERS_FCC
#undef BOOST_CONTEXT_INLINE_CLOBBERS

#endif // BOOST_CONTEXT_DETAIL_FCONTEXT_MIPS64_N64_ELF_INLINE_H
