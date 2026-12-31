
//          Copyright Oliver Kowalke 2026.
// Distributed under the Boost Software License, Version 1.0.
//    (See accompanying file LICENSE_1_0.txt or copy at
//          http://www.boost.org/LICENSE_1_0.txt)

// Values that the compiler keeps in registers must survive a switch to another context and
// back although that context leaves every register trashed, and each context keeps its own
// floating-point control state (MXCSR, x87 control-word).
//
// With the assembled implementation the switch is a call and jump_fcontext() itself preserves
// the callee-saved registers. With BOOST_USE_INLINE_ASM it is an asm statement and the
// compiler is told which registers it destroys: a register missing from that list shows up
// here as a corrupted value.
//
// With BOOST_USE_TSX (b2 htm=tsx) the x86 contexts of a thread share the floating-point
// control state instead, and a switch must not abort the RTM transaction it runs in.
//
// Supported architectures only, a no-op elsewhere.

#include <boost/context/detail/fcontext.hpp>
#include <boost/core/lightweight_test.hpp>

#if ( defined(__x86_64__) || defined(__i386__) || \
      defined(__powerpc__) || defined(__ppc__) || defined(__ppc64__) || \
      ( defined(__riscv) && ( __riscv_xlen == 64) ) || \
      defined(__s390x__) || ( defined(__sparc__) && defined(__arch64__) ) || \
      ( defined(__alpha__) && ! defined(__clang__) ) || defined(__loongarch64) || \
      ( defined(__mips__) && ! defined(__mips16) && ! defined(__mips_micromips) && \
        ( ( defined(_ABIO32) && ( _MIPS_SIM == _ABIO32) ) || ( defined(_ABI64) && ( _MIPS_SIM == _ABI64) ) ) ) || \
      ( defined(__aarch64__) && ! defined(__ILP32__) ) || defined(__arm__) ) && \
    ( defined(__GNUC__) || defined(__clang__) ) && ( ! defined(_WIN32) || defined(__x86_64__) || defined(__i386__) )

#include <cstddef>
#include <cstdint>

namespace ctx = boost::context::detail;

#define BOOST_CONTEXT_TEST_REGS(X) \
    X(0) X(1) X(2) X(3) X(4) X(5) X(6) X(7) X(8) X(9) X(10) X(11) X(12) X(13) X(14) X(15)

static volatile std::uint64_t isrc[ 16];
static volatile double dsrc[ 16];

#if ! ( defined(__x86_64__) || defined(__i386__) || defined(__aarch64__) )
// source of garbage for the floating point registers
static double garbage_double = 1.5;
#endif

// register names in the assembler dialect of the target
#if defined(__ELF__)
# define BOOST_CONTEXT_TEST_GPR(n) "%%r" #n
# define BOOST_CONTEXT_TEST_FPR(n) "%%f" #n
#elif defined(_AIX)
# define BOOST_CONTEXT_TEST_GPR(n) #n
# define BOOST_CONTEXT_TEST_FPR(n) #n
#elif defined(__APPLE__) && defined(__MACH__)
# define BOOST_CONTEXT_TEST_GPR(n) "r" #n
# define BOOST_CONTEXT_TEST_FPR(n) "f" #n
#endif

#if defined(__x86_64__)

// Registers of ISA extensions that the translation unit enables. A build with -mapxf or
// -mavx512f (run on a CPU or an emulator that has them) checks that the switch clobbers
// r16-r31 or xmm16-xmm31 as far as the compiler keeps the 16 integers or 16 doubles of
// test_registers() there (at -O2 GCC keeps both there, Clang only the integers).
#if defined(__APX_F__)
# define BOOST_CONTEXT_TEST_TRASH_APX \
    "movq %%rax, %%r16\n\t" \
    "movq %%rax, %%r17\n\t" \
    "movq %%rax, %%r18\n\t" \
    "movq %%rax, %%r19\n\t" \
    "movq %%rax, %%r20\n\t" \
    "movq %%rax, %%r21\n\t" \
    "movq %%rax, %%r22\n\t" \
    "movq %%rax, %%r23\n\t" \
    "movq %%rax, %%r24\n\t" \
    "movq %%rax, %%r25\n\t" \
    "movq %%rax, %%r26\n\t" \
    "movq %%rax, %%r27\n\t" \
    "movq %%rax, %%r28\n\t" \
    "movq %%rax, %%r29\n\t" \
    "movq %%rax, %%r30\n\t" \
    "movq %%rax, %%r31\n\t"
# define BOOST_CONTEXT_TEST_TRASH_APX_CLOBBERS \
    , "r16", "r17", "r18", "r19", "r20", "r21", "r22", "r23", \
      "r24", "r25", "r26", "r27", "r28", "r29", "r30", "r31"
#else
# define BOOST_CONTEXT_TEST_TRASH_APX
# define BOOST_CONTEXT_TEST_TRASH_APX_CLOBBERS
#endif

#if defined(__AVX512F__)
# define BOOST_CONTEXT_TEST_TRASH_AVX512 \
    "vmovq %%rax, %%xmm16\n\t" \
    "vmovq %%rax, %%xmm17\n\t" \
    "vmovq %%rax, %%xmm18\n\t" \
    "vmovq %%rax, %%xmm19\n\t" \
    "vmovq %%rax, %%xmm20\n\t" \
    "vmovq %%rax, %%xmm21\n\t" \
    "vmovq %%rax, %%xmm22\n\t" \
    "vmovq %%rax, %%xmm23\n\t" \
    "vmovq %%rax, %%xmm24\n\t" \
    "vmovq %%rax, %%xmm25\n\t" \
    "vmovq %%rax, %%xmm26\n\t" \
    "vmovq %%rax, %%xmm27\n\t" \
    "vmovq %%rax, %%xmm28\n\t" \
    "vmovq %%rax, %%xmm29\n\t" \
    "vmovq %%rax, %%xmm30\n\t" \
    "vmovq %%rax, %%xmm31\n\t"
# define BOOST_CONTEXT_TEST_TRASH_AVX512_CLOBBERS \
    , "xmm16", "xmm17", "xmm18", "xmm19", "xmm20", "xmm21", "xmm22", "xmm23", \
      "xmm24", "xmm25", "xmm26", "xmm27", "xmm28", "xmm29", "xmm30", "xmm31"
#else
# define BOOST_CONTEXT_TEST_TRASH_AVX512
# define BOOST_CONTEXT_TEST_TRASH_AVX512_CLOBBERS
#endif

// what another context could have left behind in any register but rsp and rbp; always
// inlined so that the garbage is in the registers at the switch also without optimization
static inline __attribute__(( always_inline )) void trash_registers() {
    __asm__ __volatile__(
        "movabsq $0xdeadbeefdeadbeef, %%rax\n\t"
        "movq %%rax, %%rbx\n\t"
        "movq %%rax, %%rcx\n\t"
        "movq %%rax, %%rdx\n\t"
        "movq %%rax, %%rsi\n\t"
        "movq %%rax, %%rdi\n\t"
        "movq %%rax, %%r8\n\t"
        "movq %%rax, %%r9\n\t"
        "movq %%rax, %%r10\n\t"
        "movq %%rax, %%r11\n\t"
        "movq %%rax, %%r12\n\t"
        "movq %%rax, %%r13\n\t"
        "movq %%rax, %%r14\n\t"
        "movq %%rax, %%r15\n\t"
        BOOST_CONTEXT_TEST_TRASH_APX
        "movq %%rax, %%xmm0\n\t"
        "movq %%rax, %%xmm1\n\t"
        "movq %%rax, %%xmm2\n\t"
        "movq %%rax, %%xmm3\n\t"
        "movq %%rax, %%xmm4\n\t"
        "movq %%rax, %%xmm5\n\t"
        "movq %%rax, %%xmm6\n\t"
        "movq %%rax, %%xmm7\n\t"
        "movq %%rax, %%xmm8\n\t"
        "movq %%rax, %%xmm9\n\t"
        "movq %%rax, %%xmm10\n\t"
        "movq %%rax, %%xmm11\n\t"
        "movq %%rax, %%xmm12\n\t"
        "movq %%rax, %%xmm13\n\t"
        "movq %%rax, %%xmm14\n\t"
        "movq %%rax, %%xmm15\n\t"
        BOOST_CONTEXT_TEST_TRASH_AVX512
        :
        :
        : "rax", "rbx", "rcx", "rdx", "rsi", "rdi", "r8", "r9", "r10", "r11", "r12", "r13",
          "r14", "r15" BOOST_CONTEXT_TEST_TRASH_APX_CLOBBERS
          , "xmm0", "xmm1", "xmm2", "xmm3", "xmm4", "xmm5", "xmm6", "xmm7",
          "xmm8", "xmm9", "xmm10", "xmm11", "xmm12", "xmm13", "xmm14", "xmm15"
          BOOST_CONTEXT_TEST_TRASH_AVX512_CLOBBERS
          , "memory", "cc");
}

# undef BOOST_CONTEXT_TEST_TRASH_APX
# undef BOOST_CONTEXT_TEST_TRASH_APX_CLOBBERS
# undef BOOST_CONTEXT_TEST_TRASH_AVX512
# undef BOOST_CONTEXT_TEST_TRASH_AVX512_CLOBBERS

#elif defined(__i386__)

#if defined(__SSE__)
# define BOOST_CONTEXT_TEST_TRASH_FPU \
    "movd %%ebx, %%xmm0\n\t" \
    "movd %%ebx, %%xmm1\n\t" \
    "movd %%ebx, %%xmm2\n\t" \
    "movd %%ebx, %%xmm3\n\t" \
    "movd %%ebx, %%xmm4\n\t" \
    "movd %%ebx, %%xmm5\n\t" \
    "movd %%ebx, %%xmm6\n\t" \
    "movd %%ebx, %%xmm7"
# define BOOST_CONTEXT_TEST_TRASH_FPU_CLOBBERS \
    , "xmm0", "xmm1", "xmm2", "xmm3", "xmm4", "xmm5", "xmm6", "xmm7"
#else
# define BOOST_CONTEXT_TEST_TRASH_FPU
# define BOOST_CONTEXT_TEST_TRASH_FPU_CLOBBERS
#endif

// what another context could have left behind in any register but esp and ebp; always
// inlined so that the garbage is in the registers at the switch also without optimization
static inline __attribute__(( always_inline )) void trash_registers() {
    __asm__ __volatile__(
        "movl $0xdeadbeef, %%eax\n\t"
        "movl $0xdeadbeef, %%ebx\n\t"
        "movl $0xdeadbeef, %%ecx\n\t"
        "movl $0xdeadbeef, %%edx\n\t"
        "movl $0xdeadbeef, %%esi\n\t"
        "movl $0xdeadbeef, %%edi\n\t"
        BOOST_CONTEXT_TEST_TRASH_FPU
        :
        :
        : "eax", "ebx", "ecx", "edx", "esi", "edi" BOOST_CONTEXT_TEST_TRASH_FPU_CLOBBERS
          , "memory", "cc");
}

# undef BOOST_CONTEXT_TEST_TRASH_FPU
# undef BOOST_CONTEXT_TEST_TRASH_FPU_CLOBBERS

#elif defined(__powerpc64__) || defined(__ppc64__)

#if defined(__APPLE__) && defined(__MACH__)
# define BOOST_CONTEXT_TEST_TRASH_R2 \
    "mr    " BOOST_CONTEXT_TEST_GPR(2) ", " BOOST_CONTEXT_TEST_GPR(0) "\n\t"
# define BOOST_CONTEXT_TEST_CLOBBER_R2 , "r2"
#else
# define BOOST_CONTEXT_TEST_TRASH_R2
# define BOOST_CONTEXT_TEST_CLOBBER_R2
#endif

// what another context could have left behind in every clobbered register (r0, r6-r12,
// r14-r29, on Darwin r2 and the FPRs); always inlined so that the garbage is in the
// registers at the switch also without optimization
static inline __attribute__(( always_inline )) void trash_registers() {
    __asm__ __volatile__(
        "li    " BOOST_CONTEXT_TEST_GPR(0) ", 12345\n\t"
        "mr    " BOOST_CONTEXT_TEST_GPR(6) ", " BOOST_CONTEXT_TEST_GPR(0) "\n\t"
        "mr    " BOOST_CONTEXT_TEST_GPR(7) ", " BOOST_CONTEXT_TEST_GPR(0) "\n\t"
        "mr    " BOOST_CONTEXT_TEST_GPR(8) ", " BOOST_CONTEXT_TEST_GPR(0) "\n\t"
        "mr    " BOOST_CONTEXT_TEST_GPR(9) ", " BOOST_CONTEXT_TEST_GPR(0) "\n\t"
        "mr    " BOOST_CONTEXT_TEST_GPR(10) ", " BOOST_CONTEXT_TEST_GPR(0) "\n\t"
        "mr    " BOOST_CONTEXT_TEST_GPR(11) ", " BOOST_CONTEXT_TEST_GPR(0) "\n\t"
        "mr    " BOOST_CONTEXT_TEST_GPR(12) ", " BOOST_CONTEXT_TEST_GPR(0) "\n\t"
        "mr    " BOOST_CONTEXT_TEST_GPR(14) ", " BOOST_CONTEXT_TEST_GPR(0) "\n\t"
        "mr    " BOOST_CONTEXT_TEST_GPR(15) ", " BOOST_CONTEXT_TEST_GPR(0) "\n\t"
        "mr    " BOOST_CONTEXT_TEST_GPR(16) ", " BOOST_CONTEXT_TEST_GPR(0) "\n\t"
        "mr    " BOOST_CONTEXT_TEST_GPR(17) ", " BOOST_CONTEXT_TEST_GPR(0) "\n\t"
        "mr    " BOOST_CONTEXT_TEST_GPR(18) ", " BOOST_CONTEXT_TEST_GPR(0) "\n\t"
        "mr    " BOOST_CONTEXT_TEST_GPR(19) ", " BOOST_CONTEXT_TEST_GPR(0) "\n\t"
        "mr    " BOOST_CONTEXT_TEST_GPR(20) ", " BOOST_CONTEXT_TEST_GPR(0) "\n\t"
        "mr    " BOOST_CONTEXT_TEST_GPR(21) ", " BOOST_CONTEXT_TEST_GPR(0) "\n\t"
        "mr    " BOOST_CONTEXT_TEST_GPR(22) ", " BOOST_CONTEXT_TEST_GPR(0) "\n\t"
        "mr    " BOOST_CONTEXT_TEST_GPR(23) ", " BOOST_CONTEXT_TEST_GPR(0) "\n\t"
        "mr    " BOOST_CONTEXT_TEST_GPR(24) ", " BOOST_CONTEXT_TEST_GPR(0) "\n\t"
        "mr    " BOOST_CONTEXT_TEST_GPR(25) ", " BOOST_CONTEXT_TEST_GPR(0) "\n\t"
        "mr    " BOOST_CONTEXT_TEST_GPR(26) ", " BOOST_CONTEXT_TEST_GPR(0) "\n\t"
        "mr    " BOOST_CONTEXT_TEST_GPR(27) ", " BOOST_CONTEXT_TEST_GPR(0) "\n\t"
        "mr    " BOOST_CONTEXT_TEST_GPR(28) ", " BOOST_CONTEXT_TEST_GPR(0) "\n\t"
        "mr    " BOOST_CONTEXT_TEST_GPR(29) ", " BOOST_CONTEXT_TEST_GPR(0) "\n\t"
        BOOST_CONTEXT_TEST_TRASH_R2
        "lfd   " BOOST_CONTEXT_TEST_FPR(0) ", 0(%0)\n\t"
        "fmr   " BOOST_CONTEXT_TEST_FPR(1) ", " BOOST_CONTEXT_TEST_FPR(0) "\n\t"
        "fmr   " BOOST_CONTEXT_TEST_FPR(2) ", " BOOST_CONTEXT_TEST_FPR(0) "\n\t"
        "fmr   " BOOST_CONTEXT_TEST_FPR(3) ", " BOOST_CONTEXT_TEST_FPR(0) "\n\t"
        "fmr   " BOOST_CONTEXT_TEST_FPR(4) ", " BOOST_CONTEXT_TEST_FPR(0) "\n\t"
        "fmr   " BOOST_CONTEXT_TEST_FPR(5) ", " BOOST_CONTEXT_TEST_FPR(0) "\n\t"
        "fmr   " BOOST_CONTEXT_TEST_FPR(6) ", " BOOST_CONTEXT_TEST_FPR(0) "\n\t"
        "fmr   " BOOST_CONTEXT_TEST_FPR(7) ", " BOOST_CONTEXT_TEST_FPR(0) "\n\t"
        "fmr   " BOOST_CONTEXT_TEST_FPR(8) ", " BOOST_CONTEXT_TEST_FPR(0) "\n\t"
        "fmr   " BOOST_CONTEXT_TEST_FPR(9) ", " BOOST_CONTEXT_TEST_FPR(0) "\n\t"
        "fmr   " BOOST_CONTEXT_TEST_FPR(10) ", " BOOST_CONTEXT_TEST_FPR(0) "\n\t"
        "fmr   " BOOST_CONTEXT_TEST_FPR(11) ", " BOOST_CONTEXT_TEST_FPR(0) "\n\t"
        "fmr   " BOOST_CONTEXT_TEST_FPR(12) ", " BOOST_CONTEXT_TEST_FPR(0) "\n\t"
        "fmr   " BOOST_CONTEXT_TEST_FPR(13) ", " BOOST_CONTEXT_TEST_FPR(0) "\n\t"
        "fmr   " BOOST_CONTEXT_TEST_FPR(14) ", " BOOST_CONTEXT_TEST_FPR(0) "\n\t"
        "fmr   " BOOST_CONTEXT_TEST_FPR(15) ", " BOOST_CONTEXT_TEST_FPR(0) "\n\t"
        "fmr   " BOOST_CONTEXT_TEST_FPR(16) ", " BOOST_CONTEXT_TEST_FPR(0) "\n\t"
        "fmr   " BOOST_CONTEXT_TEST_FPR(17) ", " BOOST_CONTEXT_TEST_FPR(0) "\n\t"
        "fmr   " BOOST_CONTEXT_TEST_FPR(18) ", " BOOST_CONTEXT_TEST_FPR(0) "\n\t"
        "fmr   " BOOST_CONTEXT_TEST_FPR(19) ", " BOOST_CONTEXT_TEST_FPR(0) "\n\t"
        "fmr   " BOOST_CONTEXT_TEST_FPR(20) ", " BOOST_CONTEXT_TEST_FPR(0) "\n\t"
        "fmr   " BOOST_CONTEXT_TEST_FPR(21) ", " BOOST_CONTEXT_TEST_FPR(0) "\n\t"
        "fmr   " BOOST_CONTEXT_TEST_FPR(22) ", " BOOST_CONTEXT_TEST_FPR(0) "\n\t"
        "fmr   " BOOST_CONTEXT_TEST_FPR(23) ", " BOOST_CONTEXT_TEST_FPR(0) "\n\t"
        "fmr   " BOOST_CONTEXT_TEST_FPR(24) ", " BOOST_CONTEXT_TEST_FPR(0) "\n\t"
        "fmr   " BOOST_CONTEXT_TEST_FPR(25) ", " BOOST_CONTEXT_TEST_FPR(0) "\n\t"
        "fmr   " BOOST_CONTEXT_TEST_FPR(26) ", " BOOST_CONTEXT_TEST_FPR(0) "\n\t"
        "fmr   " BOOST_CONTEXT_TEST_FPR(27) ", " BOOST_CONTEXT_TEST_FPR(0) "\n\t"
        "fmr   " BOOST_CONTEXT_TEST_FPR(28) ", " BOOST_CONTEXT_TEST_FPR(0) "\n\t"
        "fmr   " BOOST_CONTEXT_TEST_FPR(29) ", " BOOST_CONTEXT_TEST_FPR(0) "\n\t"
        "fmr   " BOOST_CONTEXT_TEST_FPR(30) ", " BOOST_CONTEXT_TEST_FPR(0) "\n\t"
        "fmr   " BOOST_CONTEXT_TEST_FPR(31) ", " BOOST_CONTEXT_TEST_FPR(0)
        :
        : "r"( & garbage_double)
        : "r0", "r6", "r7", "r8", "r9", "r10", "r11", "r12", "r14", "r15", "r16", "r17",
          "r18", "r19", "r20", "r21", "r22", "r23", "r24", "r25", "r26", "r27", "r28", "r29"
          BOOST_CONTEXT_TEST_CLOBBER_R2
          , "fr0", "fr1", "fr2", "fr3", "fr4", "fr5", "fr6", "fr7", "fr8", "fr9", "fr10", "fr11",
          "fr12", "fr13", "fr14", "fr15", "fr16", "fr17", "fr18", "fr19", "fr20", "fr21",
          "fr22", "fr23", "fr24", "fr25", "fr26", "fr27", "fr28", "fr29", "fr30", "fr31",
          "memory", "cc");
}

# undef BOOST_CONTEXT_TEST_TRASH_R2
# undef BOOST_CONTEXT_TEST_CLOBBER_R2

#elif defined(__powerpc__) || defined(__ppc__)

#if defined(__APPLE__) && defined(__MACH__)
# define BOOST_CONTEXT_TEST_TRASH_R2 \
    "mr    " BOOST_CONTEXT_TEST_GPR(2) ", " BOOST_CONTEXT_TEST_GPR(0) "\n\t"
# define BOOST_CONTEXT_TEST_CLOBBER_R2 , "r2"
#else
# define BOOST_CONTEXT_TEST_TRASH_R2
# define BOOST_CONTEXT_TEST_CLOBBER_R2
#endif

// r13 is callee-saved on 32-bit AIX and clobbered by the inline switch; the out-of-line
// .S sources do not preserve r13, so the AIX check is limited to BOOST_USE_INLINE_ASM.
// r13 is likewise callee-saved and clobbered on 32-bit Darwin.
#if ( defined(__APPLE__) && defined(__MACH__) ) || \
    ( defined(_AIX) && defined(BOOST_USE_INLINE_ASM) )
# define BOOST_CONTEXT_TEST_TRASH_R13 \
    "mr    " BOOST_CONTEXT_TEST_GPR(13) ", " BOOST_CONTEXT_TEST_GPR(0) "\n\t"
# define BOOST_CONTEXT_TEST_CLOBBER_R13 , "r13"
#else
# define BOOST_CONTEXT_TEST_TRASH_R13
# define BOOST_CONTEXT_TEST_CLOBBER_R13
#endif

#if ! defined(_SOFT_FLOAT) && ! defined(__NO_FPRS__)
# define BOOST_CONTEXT_TEST_TRASH_FPU \
    "lfd   " BOOST_CONTEXT_TEST_FPR(0) ", 0(%0)\n\t" \
    "fmr   " BOOST_CONTEXT_TEST_FPR(1) ", " BOOST_CONTEXT_TEST_FPR(0) "\n\t" \
    "fmr   " BOOST_CONTEXT_TEST_FPR(2) ", " BOOST_CONTEXT_TEST_FPR(0) "\n\t" \
    "fmr   " BOOST_CONTEXT_TEST_FPR(3) ", " BOOST_CONTEXT_TEST_FPR(0) "\n\t" \
    "fmr   " BOOST_CONTEXT_TEST_FPR(4) ", " BOOST_CONTEXT_TEST_FPR(0) "\n\t" \
    "fmr   " BOOST_CONTEXT_TEST_FPR(5) ", " BOOST_CONTEXT_TEST_FPR(0) "\n\t" \
    "fmr   " BOOST_CONTEXT_TEST_FPR(6) ", " BOOST_CONTEXT_TEST_FPR(0) "\n\t" \
    "fmr   " BOOST_CONTEXT_TEST_FPR(7) ", " BOOST_CONTEXT_TEST_FPR(0) "\n\t" \
    "fmr   " BOOST_CONTEXT_TEST_FPR(8) ", " BOOST_CONTEXT_TEST_FPR(0) "\n\t" \
    "fmr   " BOOST_CONTEXT_TEST_FPR(9) ", " BOOST_CONTEXT_TEST_FPR(0) "\n\t" \
    "fmr   " BOOST_CONTEXT_TEST_FPR(10) ", " BOOST_CONTEXT_TEST_FPR(0) "\n\t" \
    "fmr   " BOOST_CONTEXT_TEST_FPR(11) ", " BOOST_CONTEXT_TEST_FPR(0) "\n\t" \
    "fmr   " BOOST_CONTEXT_TEST_FPR(12) ", " BOOST_CONTEXT_TEST_FPR(0) "\n\t" \
    "fmr   " BOOST_CONTEXT_TEST_FPR(13) ", " BOOST_CONTEXT_TEST_FPR(0) "\n\t" \
    "fmr   " BOOST_CONTEXT_TEST_FPR(14) ", " BOOST_CONTEXT_TEST_FPR(0) "\n\t" \
    "fmr   " BOOST_CONTEXT_TEST_FPR(15) ", " BOOST_CONTEXT_TEST_FPR(0) "\n\t" \
    "fmr   " BOOST_CONTEXT_TEST_FPR(16) ", " BOOST_CONTEXT_TEST_FPR(0) "\n\t" \
    "fmr   " BOOST_CONTEXT_TEST_FPR(17) ", " BOOST_CONTEXT_TEST_FPR(0) "\n\t" \
    "fmr   " BOOST_CONTEXT_TEST_FPR(18) ", " BOOST_CONTEXT_TEST_FPR(0) "\n\t" \
    "fmr   " BOOST_CONTEXT_TEST_FPR(19) ", " BOOST_CONTEXT_TEST_FPR(0) "\n\t" \
    "fmr   " BOOST_CONTEXT_TEST_FPR(20) ", " BOOST_CONTEXT_TEST_FPR(0) "\n\t" \
    "fmr   " BOOST_CONTEXT_TEST_FPR(21) ", " BOOST_CONTEXT_TEST_FPR(0) "\n\t" \
    "fmr   " BOOST_CONTEXT_TEST_FPR(22) ", " BOOST_CONTEXT_TEST_FPR(0) "\n\t" \
    "fmr   " BOOST_CONTEXT_TEST_FPR(23) ", " BOOST_CONTEXT_TEST_FPR(0) "\n\t" \
    "fmr   " BOOST_CONTEXT_TEST_FPR(24) ", " BOOST_CONTEXT_TEST_FPR(0) "\n\t" \
    "fmr   " BOOST_CONTEXT_TEST_FPR(25) ", " BOOST_CONTEXT_TEST_FPR(0) "\n\t" \
    "fmr   " BOOST_CONTEXT_TEST_FPR(26) ", " BOOST_CONTEXT_TEST_FPR(0) "\n\t" \
    "fmr   " BOOST_CONTEXT_TEST_FPR(27) ", " BOOST_CONTEXT_TEST_FPR(0) "\n\t" \
    "fmr   " BOOST_CONTEXT_TEST_FPR(28) ", " BOOST_CONTEXT_TEST_FPR(0) "\n\t" \
    "fmr   " BOOST_CONTEXT_TEST_FPR(29) ", " BOOST_CONTEXT_TEST_FPR(0) "\n\t" \
    "fmr   " BOOST_CONTEXT_TEST_FPR(30) ", " BOOST_CONTEXT_TEST_FPR(0) "\n\t" \
    "fmr   " BOOST_CONTEXT_TEST_FPR(31) ", " BOOST_CONTEXT_TEST_FPR(0) "\n\t"
# define BOOST_CONTEXT_TEST_TRASH_FPU_CLOBBERS \
    , "fr0", "fr1", "fr2", "fr3", "fr4", "fr5", "fr6", "fr7", "fr8", "fr9", "fr10", \
      "fr11", "fr12", "fr13", "fr14", "fr15", "fr16", "fr17", "fr18", "fr19", "fr20", \
      "fr21", "fr22", "fr23", "fr24", "fr25", "fr26", "fr27", "fr28", "fr29", "fr30", "fr31"
#else
# define BOOST_CONTEXT_TEST_TRASH_FPU
# define BOOST_CONTEXT_TEST_TRASH_FPU_CLOBBERS
#endif

// what another context could have left behind in every clobbered register (r0, r6-r12,
// r14-r29, on Darwin r2, on 32-bit AIX or Darwin r13 and, on hard-float, the FPRs);
// always inlined so that the garbage is in the registers at the switch also without
// optimization
static inline __attribute__(( always_inline )) void trash_registers() {
    __asm__ __volatile__(
        "li    " BOOST_CONTEXT_TEST_GPR(0) ", 12345\n\t"
        "mr    " BOOST_CONTEXT_TEST_GPR(6) ", " BOOST_CONTEXT_TEST_GPR(0) "\n\t"
        "mr    " BOOST_CONTEXT_TEST_GPR(7) ", " BOOST_CONTEXT_TEST_GPR(0) "\n\t"
        "mr    " BOOST_CONTEXT_TEST_GPR(8) ", " BOOST_CONTEXT_TEST_GPR(0) "\n\t"
        "mr    " BOOST_CONTEXT_TEST_GPR(9) ", " BOOST_CONTEXT_TEST_GPR(0) "\n\t"
        "mr    " BOOST_CONTEXT_TEST_GPR(10) ", " BOOST_CONTEXT_TEST_GPR(0) "\n\t"
        "mr    " BOOST_CONTEXT_TEST_GPR(11) ", " BOOST_CONTEXT_TEST_GPR(0) "\n\t"
        "mr    " BOOST_CONTEXT_TEST_GPR(12) ", " BOOST_CONTEXT_TEST_GPR(0) "\n\t"
        "mr    " BOOST_CONTEXT_TEST_GPR(14) ", " BOOST_CONTEXT_TEST_GPR(0) "\n\t"
        "mr    " BOOST_CONTEXT_TEST_GPR(15) ", " BOOST_CONTEXT_TEST_GPR(0) "\n\t"
        "mr    " BOOST_CONTEXT_TEST_GPR(16) ", " BOOST_CONTEXT_TEST_GPR(0) "\n\t"
        "mr    " BOOST_CONTEXT_TEST_GPR(17) ", " BOOST_CONTEXT_TEST_GPR(0) "\n\t"
        "mr    " BOOST_CONTEXT_TEST_GPR(18) ", " BOOST_CONTEXT_TEST_GPR(0) "\n\t"
        "mr    " BOOST_CONTEXT_TEST_GPR(19) ", " BOOST_CONTEXT_TEST_GPR(0) "\n\t"
        "mr    " BOOST_CONTEXT_TEST_GPR(20) ", " BOOST_CONTEXT_TEST_GPR(0) "\n\t"
        "mr    " BOOST_CONTEXT_TEST_GPR(21) ", " BOOST_CONTEXT_TEST_GPR(0) "\n\t"
        "mr    " BOOST_CONTEXT_TEST_GPR(22) ", " BOOST_CONTEXT_TEST_GPR(0) "\n\t"
        "mr    " BOOST_CONTEXT_TEST_GPR(23) ", " BOOST_CONTEXT_TEST_GPR(0) "\n\t"
        "mr    " BOOST_CONTEXT_TEST_GPR(24) ", " BOOST_CONTEXT_TEST_GPR(0) "\n\t"
        "mr    " BOOST_CONTEXT_TEST_GPR(25) ", " BOOST_CONTEXT_TEST_GPR(0) "\n\t"
        "mr    " BOOST_CONTEXT_TEST_GPR(26) ", " BOOST_CONTEXT_TEST_GPR(0) "\n\t"
        "mr    " BOOST_CONTEXT_TEST_GPR(27) ", " BOOST_CONTEXT_TEST_GPR(0) "\n\t"
        "mr    " BOOST_CONTEXT_TEST_GPR(28) ", " BOOST_CONTEXT_TEST_GPR(0) "\n\t"
        "mr    " BOOST_CONTEXT_TEST_GPR(29) ", " BOOST_CONTEXT_TEST_GPR(0) "\n\t"
        BOOST_CONTEXT_TEST_TRASH_R2
        BOOST_CONTEXT_TEST_TRASH_R13
        BOOST_CONTEXT_TEST_TRASH_FPU
        :
        : "r"( & garbage_double)
        : "r0", "r6", "r7", "r8", "r9", "r10", "r11", "r12", "r14", "r15", "r16", "r17",
          "r18", "r19", "r20", "r21", "r22", "r23", "r24", "r25", "r26", "r27", "r28", "r29"
          BOOST_CONTEXT_TEST_TRASH_FPU_CLOBBERS
          BOOST_CONTEXT_TEST_CLOBBER_R2
          BOOST_CONTEXT_TEST_CLOBBER_R13
          , "memory", "cc");
}

# undef BOOST_CONTEXT_TEST_TRASH_FPU
# undef BOOST_CONTEXT_TEST_TRASH_FPU_CLOBBERS
# undef BOOST_CONTEXT_TEST_TRASH_R2
# undef BOOST_CONTEXT_TEST_TRASH_R13
# undef BOOST_CONTEXT_TEST_CLOBBER_R2
# undef BOOST_CONTEXT_TEST_CLOBBER_R13

#elif defined(__riscv) && ( __riscv_xlen == 64)

#if defined(__riscv_flen) && ( __riscv_flen >= 64)
# define BOOST_CONTEXT_TEST_TRASH_FPU \
    "fld   f0, 0(%0)\n\t" \
    "fmv.d f1, f0\n\t" \
    "fmv.d f2, f0\n\t" \
    "fmv.d f3, f0\n\t" \
    "fmv.d f4, f0\n\t" \
    "fmv.d f5, f0\n\t" \
    "fmv.d f6, f0\n\t" \
    "fmv.d f7, f0\n\t" \
    "fmv.d f8, f0\n\t" \
    "fmv.d f9, f0\n\t" \
    "fmv.d f10, f0\n\t" \
    "fmv.d f11, f0\n\t" \
    "fmv.d f12, f0\n\t" \
    "fmv.d f13, f0\n\t" \
    "fmv.d f14, f0\n\t" \
    "fmv.d f15, f0\n\t" \
    "fmv.d f16, f0\n\t" \
    "fmv.d f17, f0\n\t" \
    "fmv.d f18, f0\n\t" \
    "fmv.d f19, f0\n\t" \
    "fmv.d f20, f0\n\t" \
    "fmv.d f21, f0\n\t" \
    "fmv.d f22, f0\n\t" \
    "fmv.d f23, f0\n\t" \
    "fmv.d f24, f0\n\t" \
    "fmv.d f25, f0\n\t" \
    "fmv.d f26, f0\n\t" \
    "fmv.d f27, f0\n\t" \
    "fmv.d f28, f0\n\t" \
    "fmv.d f29, f0\n\t" \
    "fmv.d f30, f0\n\t" \
    "fmv.d f31, f0\n\t"
# define BOOST_CONTEXT_TEST_TRASH_FPU_CLOBBERS \
    , "f0", "f1", "f2", "f3", "f4", "f5", "f6", "f7", "f8", "f9", "f10", "f11", \
      "f12", "f13", "f14", "f15", "f16", "f17", "f18", "f19", "f20", "f21", "f22", \
      "f23", "f24", "f25", "f26", "f27", "f28", "f29", "f30", "f31"
#else
# define BOOST_CONTEXT_TEST_TRASH_FPU
# define BOOST_CONTEXT_TEST_TRASH_FPU_CLOBBERS
#endif

// what another context could have left behind in every clobbered register (ra, t0-t6,
// a3-a7, s1-s11 and the FPRs); always inlined so that the garbage is in the registers at
// the switch also without optimization
static inline __attribute__(( always_inline )) void trash_registers() {
    __asm__ __volatile__(
        BOOST_CONTEXT_TEST_TRASH_FPU
        "li    t0, 12345\n\t"
        "mv    t1, t0\n\t"
        "mv    t2, t0\n\t"
        "mv    t3, t0\n\t"
        "mv    t4, t0\n\t"
        "mv    t5, t0\n\t"
        "mv    t6, t0\n\t"
        "mv    a3, t0\n\t"
        "mv    a4, t0\n\t"
        "mv    a5, t0\n\t"
        "mv    a6, t0\n\t"
        "mv    a7, t0\n\t"
        "mv    s1, t0\n\t"
        "mv    s2, t0\n\t"
        "mv    s3, t0\n\t"
        "mv    s4, t0\n\t"
        "mv    s5, t0\n\t"
        "mv    s6, t0\n\t"
        "mv    s7, t0\n\t"
        "mv    s8, t0\n\t"
        "mv    s9, t0\n\t"
        "mv    s10, t0\n\t"
        "mv    s11, t0\n\t"
        "mv    ra, t0"
        :
        : "r"( & garbage_double)
        : "ra", "t0", "t1", "t2", "t3", "t4", "t5", "t6", "a3", "a4", "a5", "a6", "a7",
          "s1", "s2", "s3", "s4", "s5", "s6", "s7", "s8", "s9", "s10", "s11"
          BOOST_CONTEXT_TEST_TRASH_FPU_CLOBBERS
          , "memory");
}

# undef BOOST_CONTEXT_TEST_TRASH_FPU
# undef BOOST_CONTEXT_TEST_TRASH_FPU_CLOBBERS

#elif defined(__s390x__)

// what another context could have left behind in every clobbered register (r0, r1,
// r5-r10, r14 and the FPRs); always inlined so that the garbage is in the registers at
// the switch also without optimization
static inline __attribute__(( always_inline )) void trash_registers() {
    __asm__ __volatile__(
        "lghi  %%r0, 12345\n\t"
        "lgr   %%r1, %%r0\n\t"
        "lgr   %%r5, %%r0\n\t"
        "lgr   %%r6, %%r0\n\t"
        "lgr   %%r7, %%r0\n\t"
        "lgr   %%r8, %%r0\n\t"
        "lgr   %%r9, %%r0\n\t"
        "lgr   %%r10, %%r0\n\t"
        "lgr   %%r14, %%r0\n\t"
        "ld    %%f0, 0(%0)\n\t"
        "ld    %%f1, 0(%0)\n\t"
        "ld    %%f2, 0(%0)\n\t"
        "ld    %%f3, 0(%0)\n\t"
        "ld    %%f4, 0(%0)\n\t"
        "ld    %%f5, 0(%0)\n\t"
        "ld    %%f6, 0(%0)\n\t"
        "ld    %%f7, 0(%0)\n\t"
        "ld    %%f8, 0(%0)\n\t"
        "ld    %%f9, 0(%0)\n\t"
        "ld    %%f10, 0(%0)\n\t"
        "ld    %%f11, 0(%0)\n\t"
        "ld    %%f12, 0(%0)\n\t"
        "ld    %%f13, 0(%0)\n\t"
        "ld    %%f14, 0(%0)\n\t"
        "ld    %%f15, 0(%0)"
        :
        : "r"( & garbage_double)
        : "r0", "r1", "r5", "r6", "r7", "r8", "r9", "r10", "r14",
          "f0", "f1", "f2", "f3", "f4", "f5", "f6", "f7", "f8", "f9", "f10", "f11",
          "f12", "f13", "f14", "f15", "memory", "cc");
}

#elif defined(__loongarch64)

#if defined(__loongarch_frlen) && ( __loongarch_frlen != 0 )
# define BOOST_CONTEXT_TEST_TRASH_FPU \
    "fld.d  $f0, %0, 0\n\t" \
    "fld.d  $f1, %0, 0\n\t" \
    "fld.d  $f2, %0, 0\n\t" \
    "fld.d  $f3, %0, 0\n\t" \
    "fld.d  $f4, %0, 0\n\t" \
    "fld.d  $f5, %0, 0\n\t" \
    "fld.d  $f6, %0, 0\n\t" \
    "fld.d  $f7, %0, 0\n\t" \
    "fld.d  $f8, %0, 0\n\t" \
    "fld.d  $f9, %0, 0\n\t" \
    "fld.d  $f10, %0, 0\n\t" \
    "fld.d  $f11, %0, 0\n\t" \
    "fld.d  $f12, %0, 0\n\t" \
    "fld.d  $f13, %0, 0\n\t" \
    "fld.d  $f14, %0, 0\n\t" \
    "fld.d  $f15, %0, 0\n\t" \
    "fld.d  $f16, %0, 0\n\t" \
    "fld.d  $f17, %0, 0\n\t" \
    "fld.d  $f18, %0, 0\n\t" \
    "fld.d  $f19, %0, 0\n\t" \
    "fld.d  $f20, %0, 0\n\t" \
    "fld.d  $f21, %0, 0\n\t" \
    "fld.d  $f22, %0, 0\n\t" \
    "fld.d  $f23, %0, 0\n\t" \
    "fld.d  $f24, %0, 0\n\t" \
    "fld.d  $f25, %0, 0\n\t" \
    "fld.d  $f26, %0, 0\n\t" \
    "fld.d  $f27, %0, 0\n\t" \
    "fld.d  $f28, %0, 0\n\t" \
    "fld.d  $f29, %0, 0\n\t" \
    "fld.d  $f30, %0, 0\n\t" \
    "fld.d  $f31, %0, 0\n\t"
# define BOOST_CONTEXT_TEST_TRASH_FPU_CLOBBERS \
    , "$f0", "$f1", "$f2", "$f3", "$f4", "$f5", "$f6", "$f7", "$f8", "$f9", "$f10", \
      "$f11", "$f12", "$f13", "$f14", "$f15", "$f16", "$f17", "$f18", "$f19", "$f20", \
      "$f21", "$f22", "$f23", "$f24", "$f25", "$f26", "$f27", "$f28", "$f29", "$f30", "$f31"
#else
# define BOOST_CONTEXT_TEST_TRASH_FPU
# define BOOST_CONTEXT_TEST_TRASH_FPU_CLOBBERS
#endif

// what another context could have left behind in every clobbered register (ra, a3-a7,
// t0-t8, s0-s8 and, with an FPU, the FPRs); always inlined so that the garbage is in the
// registers at the switch also without optimization
static inline __attribute__(( always_inline )) void trash_registers() {
    __asm__ __volatile__(
        BOOST_CONTEXT_TEST_TRASH_FPU
        "li.d  $t0, 12345\n\t"
        "move  $t1, $t0\n\t"
        "move  $t2, $t0\n\t"
        "move  $t3, $t0\n\t"
        "move  $t4, $t0\n\t"
        "move  $t5, $t0\n\t"
        "move  $t6, $t0\n\t"
        "move  $t7, $t0\n\t"
        "move  $t8, $t0\n\t"
        "move  $a3, $t0\n\t"
        "move  $a4, $t0\n\t"
        "move  $a5, $t0\n\t"
        "move  $a6, $t0\n\t"
        "move  $a7, $t0\n\t"
        "move  $s0, $t0\n\t"
        "move  $s1, $t0\n\t"
        "move  $s2, $t0\n\t"
        "move  $s3, $t0\n\t"
        "move  $s4, $t0\n\t"
        "move  $s5, $t0\n\t"
        "move  $s6, $t0\n\t"
        "move  $s7, $t0\n\t"
        "move  $s8, $t0\n\t"
        "move  $ra, $t0"
        :
        : "r"( & garbage_double)
        : "$ra", "$a3", "$a4", "$a5", "$a6", "$a7", "$t0", "$t1", "$t2", "$t3", "$t4", "$t5",
          "$t6", "$t7", "$t8", "$s0", "$s1", "$s2", "$s3", "$s4", "$s5", "$s6", "$s7", "$s8"
          BOOST_CONTEXT_TEST_TRASH_FPU_CLOBBERS
          , "memory");
}

# undef BOOST_CONTEXT_TEST_TRASH_FPU
# undef BOOST_CONTEXT_TEST_TRASH_FPU_CLOBBERS

#elif defined(__mips__)

#if ! defined(__mips_isa_rev) || ( __mips_isa_rev < 6)
# define BOOST_CONTEXT_TEST_TRASH_HILO "mthi  $2\n\t" "mtlo  $2\n\t"
# define BOOST_CONTEXT_TEST_TRASH_HILO_CLOBBERS , "hi", "lo"
#else
# define BOOST_CONTEXT_TEST_TRASH_HILO
# define BOOST_CONTEXT_TEST_TRASH_HILO_CLOBBERS
#endif

#if defined(__mips_hard_float) && ! defined(__mips_single_float)
# if defined(__mips_fpr) && ( __mips_fpr == 0)
// FPXX: doubles live in even registers, odd single-precision registers are not addressable
#  define BOOST_CONTEXT_TEST_FPU_LOAD "ldc1"
#  define BOOST_CONTEXT_TEST_FPU_ODD_REGS 0
# elif defined(__mips_fpr) && ( __mips_fpr == 64)
#  define BOOST_CONTEXT_TEST_FPU_LOAD "ldc1"
#  define BOOST_CONTEXT_TEST_FPU_ODD_REGS 1
# else
// 32-bit FPRs (FR=0): every register is loaded on its own; MIPS I has no ldc1
#  define BOOST_CONTEXT_TEST_FPU_LOAD "lwc1"
#  define BOOST_CONTEXT_TEST_FPU_ODD_REGS 1
# endif
# define BOOST_CONTEXT_TEST_FPU_REG(n) BOOST_CONTEXT_TEST_FPU_LOAD "  $f" #n ", 0(%0)\n\t"
# if BOOST_CONTEXT_TEST_FPU_ODD_REGS
#  define BOOST_CONTEXT_TEST_TRASH_FPU_ODD \
    BOOST_CONTEXT_TEST_FPU_REG(1) BOOST_CONTEXT_TEST_FPU_REG(3) BOOST_CONTEXT_TEST_FPU_REG(5) \
    BOOST_CONTEXT_TEST_FPU_REG(7) BOOST_CONTEXT_TEST_FPU_REG(9) BOOST_CONTEXT_TEST_FPU_REG(11) \
    BOOST_CONTEXT_TEST_FPU_REG(13) BOOST_CONTEXT_TEST_FPU_REG(15) BOOST_CONTEXT_TEST_FPU_REG(17) \
    BOOST_CONTEXT_TEST_FPU_REG(19) BOOST_CONTEXT_TEST_FPU_REG(21) BOOST_CONTEXT_TEST_FPU_REG(23) \
    BOOST_CONTEXT_TEST_FPU_REG(25) BOOST_CONTEXT_TEST_FPU_REG(27) BOOST_CONTEXT_TEST_FPU_REG(29) \
    BOOST_CONTEXT_TEST_FPU_REG(31)
# else
#  define BOOST_CONTEXT_TEST_TRASH_FPU_ODD
# endif
# define BOOST_CONTEXT_TEST_TRASH_FPU \
    BOOST_CONTEXT_TEST_FPU_REG(0) BOOST_CONTEXT_TEST_FPU_REG(2) BOOST_CONTEXT_TEST_FPU_REG(4) \
    BOOST_CONTEXT_TEST_FPU_REG(6) BOOST_CONTEXT_TEST_FPU_REG(8) BOOST_CONTEXT_TEST_FPU_REG(10) \
    BOOST_CONTEXT_TEST_FPU_REG(12) BOOST_CONTEXT_TEST_FPU_REG(14) BOOST_CONTEXT_TEST_FPU_REG(16) \
    BOOST_CONTEXT_TEST_FPU_REG(18) BOOST_CONTEXT_TEST_FPU_REG(20) BOOST_CONTEXT_TEST_FPU_REG(22) \
    BOOST_CONTEXT_TEST_FPU_REG(24) BOOST_CONTEXT_TEST_FPU_REG(26) BOOST_CONTEXT_TEST_FPU_REG(28) \
    BOOST_CONTEXT_TEST_FPU_REG(30) \
    BOOST_CONTEXT_TEST_TRASH_FPU_ODD
# define BOOST_CONTEXT_TEST_TRASH_FPU_CLOBBERS \
    , "$f0", "$f1", "$f2", "$f3", "$f4", "$f5", "$f6", "$f7", "$f8", "$f9", "$f10", \
      "$f11", "$f12", "$f13", "$f14", "$f15", "$f16", "$f17", "$f18", "$f19", "$f20", \
      "$f21", "$f22", "$f23", "$f24", "$f25", "$f26", "$f27", "$f28", "$f29", "$f30", "$f31"
#else
# define BOOST_CONTEXT_TEST_TRASH_FPU
# define BOOST_CONTEXT_TEST_TRASH_FPU_CLOBBERS
#endif

// what another context could have left behind in every clobbered register ($1-$3, $7-$22,
// $24, $25, $31, hi/lo before release 6 and, on hard-float, the FPRs) and in $23, which
// the inline switch restores; always inlined so that the garbage is in the registers at
// the switch also without optimization
static inline __attribute__(( always_inline )) void trash_registers() {
    __asm__ __volatile__(
        ".set  push\n\t"
        ".set  noat\n\t"
        BOOST_CONTEXT_TEST_TRASH_FPU
        "li    $2, 12345\n\t"
        BOOST_CONTEXT_TEST_TRASH_HILO
        "move  $1, $2\n\t"
        "move  $3, $2\n\t"
        "move  $7, $2\n\t"
        "move  $8, $2\n\t" "move  $9, $2\n\t" "move  $10, $2\n\t" "move  $11, $2\n\t"
        "move  $12, $2\n\t" "move  $13, $2\n\t" "move  $14, $2\n\t" "move  $15, $2\n\t"
        "move  $16, $2\n\t" "move  $17, $2\n\t" "move  $18, $2\n\t" "move  $19, $2\n\t"
        "move  $20, $2\n\t" "move  $21, $2\n\t" "move  $22, $2\n\t" "move  $23, $2\n\t"
        "move  $24, $2\n\t" "move  $25, $2\n\t" "move  $31, $2\n\t"
        ".set  pop"
        :
        : "r"( & garbage_double)
        : "$1", "$2", "$3", "$7", "$8", "$9", "$10", "$11", "$12", "$13", "$14", "$15",
          "$16", "$17", "$18", "$19", "$20", "$21", "$22", "$23", "$24", "$25", "$31"
          BOOST_CONTEXT_TEST_TRASH_HILO_CLOBBERS
          BOOST_CONTEXT_TEST_TRASH_FPU_CLOBBERS
          , "memory");
}

# undef BOOST_CONTEXT_TEST_TRASH_HILO
# undef BOOST_CONTEXT_TEST_TRASH_HILO_CLOBBERS
# undef BOOST_CONTEXT_TEST_FPU_LOAD
# undef BOOST_CONTEXT_TEST_FPU_ODD_REGS
# undef BOOST_CONTEXT_TEST_FPU_REG
# undef BOOST_CONTEXT_TEST_TRASH_FPU_ODD
# undef BOOST_CONTEXT_TEST_TRASH_FPU
# undef BOOST_CONTEXT_TEST_TRASH_FPU_CLOBBERS

#elif defined(__sparc__) && defined(__arch64__)

#if defined(__clang__)
# define BOOST_CONTEXT_TEST_TRASH_FP_CLOBBERS \
    , "f0", "f1", "f2", "f3", "f4", "f5", "f6", "f7", "f8", "f9", "f10", "f11", \
      "f12", "f13", "f14", "f15", "f16", "f17", "f18", "f19", "f20", "f21", "f22", "f23", \
      "f24", "f25", "f26", "f27", "f28", "f29", "f30", "f31", "f32", "f34", "f36", "f38", \
      "f40", "f42", "f44", "f46", "f48", "f50", "f52", "f54", "f56", "f58", "f60", "f62"
#else
# define BOOST_CONTEXT_TEST_TRASH_FP_CLOBBERS \
    , "f0", "f1", "f2", "f3", "f4", "f5", "f6", "f7", "f8", "f9", "f10", "f11", \
      "f12", "f13", "f14", "f15", "f16", "f17", "f18", "f19", "f20", "f21", "f22", "f23", \
      "f24", "f25", "f26", "f27", "f28", "f29", "f30", "f31", "f32", "f33", "f34", "f35", \
      "f36", "f37", "f38", "f39", "f40", "f41", "f42", "f43", "f44", "f45", "f46", "f47", \
      "f48", "f49", "f50", "f51", "f52", "f53", "f54", "f55", "f56", "f57", "f58", "f59", \
      "f60", "f61", "f62"
#endif

// what another context could have left behind in every clobbered register (g1-g4, o3-o5,
// o7, l0-l7, i0-i5 and the FPRs); always inlined so that the garbage is in the registers
// at the switch also without optimization
static inline __attribute__(( always_inline )) void trash_registers() {
    __asm__ __volatile__(
        "sethi 0xdead, %%g1\n\t"
        "mov %%g1, %%g2\n\t"
        "mov %%g1, %%g3\n\t"
        "mov %%g1, %%g4\n\t"
        "mov %%g1, %%o3\n\t"
        "mov %%g1, %%o4\n\t"
        "mov %%g1, %%o5\n\t"
        "mov %%g1, %%o7\n\t"
        "mov %%g1, %%l0\n\t"
        "mov %%g1, %%l1\n\t"
        "mov %%g1, %%l2\n\t"
        "mov %%g1, %%l3\n\t"
        "mov %%g1, %%l4\n\t"
        "mov %%g1, %%l5\n\t"
        "mov %%g1, %%l6\n\t"
        "mov %%g1, %%l7\n\t"
        "mov %%g1, %%i0\n\t"
        "mov %%g1, %%i1\n\t"
        "mov %%g1, %%i2\n\t"
        "mov %%g1, %%i3\n\t"
        "mov %%g1, %%i4\n\t"
        "mov %%g1, %%i5\n\t"
        "ldd [%0], %%f0\n\t"
        "fmovd %%f0, %%f2\n\t"
        "fmovd %%f0, %%f4\n\t"
        "fmovd %%f0, %%f6\n\t"
        "fmovd %%f0, %%f8\n\t"
        "fmovd %%f0, %%f10\n\t"
        "fmovd %%f0, %%f12\n\t"
        "fmovd %%f0, %%f14\n\t"
        "fmovd %%f0, %%f16\n\t"
        "fmovd %%f0, %%f18\n\t"
        "fmovd %%f0, %%f20\n\t"
        "fmovd %%f0, %%f22\n\t"
        "fmovd %%f0, %%f24\n\t"
        "fmovd %%f0, %%f26\n\t"
        "fmovd %%f0, %%f28\n\t"
        "fmovd %%f0, %%f30\n\t"
        "fmovd %%f0, %%f32\n\t"
        "fmovd %%f0, %%f34\n\t"
        "fmovd %%f0, %%f36\n\t"
        "fmovd %%f0, %%f38\n\t"
        "fmovd %%f0, %%f40\n\t"
        "fmovd %%f0, %%f42\n\t"
        "fmovd %%f0, %%f44\n\t"
        "fmovd %%f0, %%f46\n\t"
        "fmovd %%f0, %%f48\n\t"
        "fmovd %%f0, %%f50\n\t"
        "fmovd %%f0, %%f52\n\t"
        "fmovd %%f0, %%f54\n\t"
        "fmovd %%f0, %%f56\n\t"
        "fmovd %%f0, %%f58\n\t"
        "fmovd %%f0, %%f60\n\t"
        "fmovd %%f0, %%f62"
        :
        : "r"( & garbage_double)
        : "g1", "g2", "g3", "g4", "o3", "o4", "o5", "o7", "l0", "l1", "l2", "l3", "l4", "l5",
          "l6", "l7", "i0", "i1", "i2", "i3", "i4", "i5"
          BOOST_CONTEXT_TEST_TRASH_FP_CLOBBERS
          , "memory", "cc");
}

# undef BOOST_CONTEXT_TEST_TRASH_FP_CLOBBERS

#elif defined(__alpha__)

// what another context could have left behind in every clobbered register ($0-$8,
// $19-$28, $f0, $f1 and $f10-$f30) and in $9-$14 and $f2-$f9, which the inline switch
// restores; always inlined so that the garbage is in the registers at the switch also
// without optimization
static inline __attribute__(( always_inline )) void trash_registers() {
    __asm__ __volatile__(
        "lda   $0, 12345($31)\n\t"
        "bis   $31, $0, $1\n\t"
        "bis   $31, $0, $2\n\t"
        "bis   $31, $0, $3\n\t"
        "bis   $31, $0, $4\n\t"
        "bis   $31, $0, $5\n\t"
        "bis   $31, $0, $6\n\t"
        "bis   $31, $0, $7\n\t"
        "bis   $31, $0, $8\n\t"
        "bis   $31, $0, $9\n\t"
        "bis   $31, $0, $10\n\t"
        "bis   $31, $0, $11\n\t"
        "bis   $31, $0, $12\n\t"
        "bis   $31, $0, $13\n\t"
        "bis   $31, $0, $14\n\t"
        "bis   $31, $0, $19\n\t"
        "bis   $31, $0, $20\n\t"
        "bis   $31, $0, $21\n\t"
        "bis   $31, $0, $22\n\t"
        "bis   $31, $0, $23\n\t"
        "bis   $31, $0, $24\n\t"
        "bis   $31, $0, $25\n\t"
        "bis   $31, $0, $26\n\t"
        "bis   $31, $0, $27\n\t"
        "bis   $31, $0, $28\n\t"
        "ldt   $f0, 0(%0)\n\t"
        "ldt   $f1, 0(%0)\n\t"
        "ldt   $f2, 0(%0)\n\t"
        "ldt   $f3, 0(%0)\n\t"
        "ldt   $f4, 0(%0)\n\t"
        "ldt   $f5, 0(%0)\n\t"
        "ldt   $f6, 0(%0)\n\t"
        "ldt   $f7, 0(%0)\n\t"
        "ldt   $f8, 0(%0)\n\t"
        "ldt   $f9, 0(%0)\n\t"
        "ldt   $f10, 0(%0)\n\t"
        "ldt   $f11, 0(%0)\n\t"
        "ldt   $f12, 0(%0)\n\t"
        "ldt   $f13, 0(%0)\n\t"
        "ldt   $f14, 0(%0)\n\t"
        "ldt   $f15, 0(%0)\n\t"
        "ldt   $f16, 0(%0)\n\t"
        "ldt   $f17, 0(%0)\n\t"
        "ldt   $f18, 0(%0)\n\t"
        "ldt   $f19, 0(%0)\n\t"
        "ldt   $f20, 0(%0)\n\t"
        "ldt   $f21, 0(%0)\n\t"
        "ldt   $f22, 0(%0)\n\t"
        "ldt   $f23, 0(%0)\n\t"
        "ldt   $f24, 0(%0)\n\t"
        "ldt   $f25, 0(%0)\n\t"
        "ldt   $f26, 0(%0)\n\t"
        "ldt   $f27, 0(%0)\n\t"
        "ldt   $f28, 0(%0)\n\t"
        "ldt   $f29, 0(%0)\n\t"
        "ldt   $f30, 0(%0)"
        :
        : "r"( & garbage_double)
        : "$0", "$1", "$2", "$3", "$4", "$5", "$6", "$7", "$8", "$9", "$10", "$11", "$12",
          "$13", "$14", "$19", "$20", "$21", "$22", "$23", "$24", "$25", "$26", "$27", "$28",
          "$f0", "$f1", "$f2", "$f3", "$f4", "$f5", "$f6", "$f7", "$f8", "$f9", "$f10",
          "$f11", "$f12", "$f13", "$f14", "$f15", "$f16", "$f17", "$f18", "$f19", "$f20",
          "$f21", "$f22", "$f23", "$f24", "$f25", "$f26", "$f27", "$f28", "$f29", "$f30",
          "memory");
}

#elif defined(__aarch64__) && ! defined(__ILP32__)

#if defined(__APPLE__) || defined(__ANDROID__) || defined(__Fuchsia__)
# define BOOST_CONTEXT_TEST_ARM64_X18
# define BOOST_CONTEXT_TEST_ARM64_X18_CLOBBER
#else
# define BOOST_CONTEXT_TEST_ARM64_X18 "mov   x18, x3\n\t"
# define BOOST_CONTEXT_TEST_ARM64_X18_CLOBBER , "x18"
#endif

// what another context could have left behind in every clobbered register (x3-x17,
// x20-x28, x30 and v0-v31) and in x19, which the inline switch restores; always inlined
// so that the garbage is in the registers at the switch also without optimization
static inline __attribute__(( always_inline )) void trash_registers() {
    __asm__ __volatile__(
        "movz  x3, #0xdead\n\t"
        "movk  x3, #0xbeef, lsl #16\n\t"
        "movk  x3, #0xdead, lsl #32\n\t"
        "movk  x3, #0xbeef, lsl #48\n\t"
        "mov   x4, x3\n\t"
        "mov   x5, x3\n\t"
        "mov   x6, x3\n\t"
        "mov   x7, x3\n\t"
        "mov   x8, x3\n\t"
        "mov   x9, x3\n\t"
        "mov   x10, x3\n\t"
        "mov   x11, x3\n\t"
        "mov   x12, x3\n\t"
        "mov   x13, x3\n\t"
        "mov   x14, x3\n\t"
        "mov   x15, x3\n\t"
        "mov   x16, x3\n\t"
        "mov   x17, x3\n\t"
        BOOST_CONTEXT_TEST_ARM64_X18
        "mov   x19, x3\n\t"
        "mov   x20, x3\n\t"
        "mov   x21, x3\n\t"
        "mov   x22, x3\n\t"
        "mov   x23, x3\n\t"
        "mov   x24, x3\n\t"
        "mov   x25, x3\n\t"
        "mov   x26, x3\n\t"
        "mov   x27, x3\n\t"
        "mov   x28, x3\n\t"
        "mov   x30, x3\n\t"
        "fmov  d0, x3\n\t"
        "fmov  d1, x3\n\t"
        "fmov  d2, x3\n\t"
        "fmov  d3, x3\n\t"
        "fmov  d4, x3\n\t"
        "fmov  d5, x3\n\t"
        "fmov  d6, x3\n\t"
        "fmov  d7, x3\n\t"
        "fmov  d8, x3\n\t"
        "fmov  d9, x3\n\t"
        "fmov  d10, x3\n\t"
        "fmov  d11, x3\n\t"
        "fmov  d12, x3\n\t"
        "fmov  d13, x3\n\t"
        "fmov  d14, x3\n\t"
        "fmov  d15, x3\n\t"
        "fmov  d16, x3\n\t"
        "fmov  d17, x3\n\t"
        "fmov  d18, x3\n\t"
        "fmov  d19, x3\n\t"
        "fmov  d20, x3\n\t"
        "fmov  d21, x3\n\t"
        "fmov  d22, x3\n\t"
        "fmov  d23, x3\n\t"
        "fmov  d24, x3\n\t"
        "fmov  d25, x3\n\t"
        "fmov  d26, x3\n\t"
        "fmov  d27, x3\n\t"
        "fmov  d28, x3\n\t"
        "fmov  d29, x3\n\t"
        "fmov  d30, x3\n\t"
        "fmov  d31, x3"
        :
        :
        : "x3", "x4", "x5", "x6", "x7", "x8", "x9", "x10", "x11", "x12", "x13", "x14",
          "x15", "x16", "x17" BOOST_CONTEXT_TEST_ARM64_X18_CLOBBER, "x19", "x20", "x21",
          "x22", "x23", "x24", "x25", "x26", "x27", "x28", "x30", "v0", "v1", "v2", "v3",
          "v4", "v5", "v6", "v7", "v8", "v9", "v10", "v11", "v12", "v13", "v14", "v15",
          "v16", "v17", "v18", "v19", "v20", "v21", "v22", "v23", "v24", "v25", "v26",
          "v27", "v28", "v29", "v30", "v31", "memory", "cc");
}

# undef BOOST_CONTEXT_TEST_ARM64_X18
# undef BOOST_CONTEXT_TEST_ARM64_X18_CLOBBER

#elif defined(__arm__)

#if defined(__VFP_FP__) && ! defined(__SOFTFP__)
# define BOOST_CONTEXT_TEST_TRASH_FPU \
    "vldr  d0, [%0]\n\t" \
    "vldr  d1, [%0]\n\t" \
    "vldr  d2, [%0]\n\t" \
    "vldr  d3, [%0]\n\t" \
    "vldr  d4, [%0]\n\t" \
    "vldr  d5, [%0]\n\t" \
    "vldr  d6, [%0]\n\t" \
    "vldr  d7, [%0]\n\t" \
    "vldr  d8, [%0]\n\t" \
    "vldr  d9, [%0]\n\t" \
    "vldr  d10, [%0]\n\t" \
    "vldr  d11, [%0]\n\t" \
    "vldr  d12, [%0]\n\t" \
    "vldr  d13, [%0]\n\t" \
    "vldr  d14, [%0]\n\t" \
    "vldr  d15, [%0]\n\t" \
    BOOST_CONTEXT_TEST_TRASH_FPU_D16
# if defined(__ARM_NEON)
#  define BOOST_CONTEXT_TEST_TRASH_FPU_D16 \
    "vldr  d16, [%0]\n\t" \
    "vldr  d17, [%0]\n\t" \
    "vldr  d18, [%0]\n\t" \
    "vldr  d19, [%0]\n\t" \
    "vldr  d20, [%0]\n\t" \
    "vldr  d21, [%0]\n\t" \
    "vldr  d22, [%0]\n\t" \
    "vldr  d23, [%0]\n\t" \
    "vldr  d24, [%0]\n\t" \
    "vldr  d25, [%0]\n\t" \
    "vldr  d26, [%0]\n\t" \
    "vldr  d27, [%0]\n\t" \
    "vldr  d28, [%0]\n\t" \
    "vldr  d29, [%0]\n\t" \
    "vldr  d30, [%0]\n\t" \
    "vldr  d31, [%0]\n\t"
# else
#  define BOOST_CONTEXT_TEST_TRASH_FPU_D16
# endif
# define BOOST_CONTEXT_TEST_TRASH_FPU_CLOBBERS \
    , "d0", "d1", "d2", "d3", "d4", "d5", "d6", "d7", "d8", "d9", "d10", "d11", \
      "d12", "d13", "d14", "d15", "d16", "d17", "d18", "d19", "d20", "d21", "d22", \
      "d23", "d24", "d25", "d26", "d27", "d28", "d29", "d30", "d31"
#else
# define BOOST_CONTEXT_TEST_TRASH_FPU
# define BOOST_CONTEXT_TEST_TRASH_FPU_D16
# define BOOST_CONTEXT_TEST_TRASH_FPU_CLOBBERS
#endif

// what another context could have left behind in every clobbered register (r3-r5,
// r8, r10, r12, r14 and, in VFP mode, the D registers) and in r6, which the inline switch
// restores; always inlined so that the garbage is in the registers at the switch also
// without optimization
static inline __attribute__(( always_inline )) void trash_registers() {
#if defined(__clang__)
# pragma clang diagnostic push
# pragma clang diagnostic ignored "-Winline-asm"
#endif
    __asm__ __volatile__(
        BOOST_CONTEXT_TEST_TRASH_FPU
        "mov   r3, #123\n\t"
        "mov   r4, r3\n\t"
        "mov   r5, r3\n\t"
        "mov   r6, r3\n\t"
        "mov   r8, r3\n\t"
        "mov   r10, r3\n\t"
        "mov   r12, r3\n\t"
        "mov   r14, r3"
        :
        : "r"( & garbage_double)
        : "r3", "r4", "r5", "r6", "r8", "r10", "r12", "r14"
          BOOST_CONTEXT_TEST_TRASH_FPU_CLOBBERS
          , "memory", "cc");
#if defined(__clang__)
# pragma clang diagnostic pop
#endif
}

# undef BOOST_CONTEXT_TEST_TRASH_FPU
# undef BOOST_CONTEXT_TEST_TRASH_FPU_D16
# undef BOOST_CONTEXT_TEST_TRASH_FPU_CLOBBERS

#endif

#if defined(__x86_64__) || defined(__i386__)

// MXCSR bits 6-15: DAZ, exception masks, rounding control, FTZ; bits 0-5 are sticky flags
// that any floating-point instruction may set
static const std::uint32_t mxcsr_control = 0xffc0;
static const std::uint32_t main_mxcsr = 0x7f80;    // round toward zero
static const std::uint32_t other_mxcsr = 0xdf80;   // round up, flush to zero
static const std::uint16_t main_cw = 0x0f7f;       // round toward zero, extended precision
static const std::uint16_t other_cw = 0x077f;      // round down, extended precision

static std::uint32_t get_mxcsr() {
    std::uint32_t v;
    __asm__ __volatile__( "stmxcsr %0" : "=m"( v) );
    return v & mxcsr_control;
}

static void set_mxcsr( std::uint32_t v) {
    __asm__ __volatile__( "ldmxcsr %0" : : "m"( v) );
}

static std::uint16_t get_cw() {
    std::uint16_t v;
    __asm__ __volatile__( "fnstcw %0" : "=m"( v) );
    return v;
}

static void set_cw( std::uint16_t v) {
    __asm__ __volatile__( "fldcw %0" : : "m"( v) );
}

#endif

#if ( defined(__powerpc__) || defined(__ppc__) ) && ! defined(__powerpc64__) && ! defined(__ppc64__) && ! defined(_SOFT_FLOAT) && ! defined(__NO_FPRS__)

static std::uint32_t get_fpscr() {
    std::uint64_t v;
    __asm__ __volatile__( "mffs " BOOST_CONTEXT_TEST_FPR(0) "\n\tstfd " BOOST_CONTEXT_TEST_FPR(0) ", %0" : "=m"( v) : : "fr0", "memory");
    return static_cast< std::uint32_t >( v);
}

static void set_fpscr_rn( unsigned rn) {
    if ( rn == 1u) {
        __asm__ __volatile__( "mtfsfi 7, 1" : : : "memory");
    } else if ( rn == 2u) {
        __asm__ __volatile__( "mtfsfi 7, 2" : : : "memory");
    } else {
        __asm__ __volatile__( "mtfsfi 7, 0" : : : "memory");
    }
}

#endif

#if defined(__s390x__)

static std::uint32_t get_fpc() {
    std::uint32_t v;
    __asm__ __volatile__( "efpc %0" : "=r"( v) );
    return v;
}

static void set_fpc( std::uint32_t v) {
    __asm__ __volatile__( "sfpc %0" : : "r"( v) );
}

#endif

static void other( ctx::transfer_t t) {
    // context-function entry matches the ABI: x86_64 (rsp + 8) % 16 == 0, frame address 16
    // byte aligned; i386 (esp + 4) % 16 == 0, frame address after push ebp is 8 mod 16
#if defined(__x86_64__) && ! defined(_WIN32) && ! defined(__CYGWIN__)
    BOOST_TEST_EQ( reinterpret_cast< std::uintptr_t >( __builtin_frame_address( 0) ) % 16, 0u);
#elif defined(__i386__) && ! defined(_WIN32)
    BOOST_TEST_EQ( reinterpret_cast< std::uintptr_t >( __builtin_frame_address( 0) ) % 16, 8u);
#endif
#if ( defined(__x86_64__) || defined(__i386__) ) && ! defined(BOOST_USE_TSX)
    set_mxcsr( other_mxcsr);
    set_cw( other_cw);
#endif
#if ( defined(__powerpc__) || defined(__ppc__) ) && ! defined(__powerpc64__) && ! defined(__ppc64__) && ! defined(_SOFT_FLOAT) && ! defined(__NO_FPRS__)
    set_fpscr_rn( 2u);
#endif
#if defined(__s390x__)
    set_fpc( 2u);
#endif
    for (;;) {
#if ( defined(__x86_64__) || defined(__i386__) ) && ! defined(BOOST_USE_TSX)
        BOOST_TEST_EQ( get_mxcsr(), other_mxcsr & mxcsr_control);
        BOOST_TEST_EQ( get_cw(), other_cw);
#endif
#if ( defined(__powerpc__) || defined(__ppc__) ) && ! defined(__powerpc64__) && ! defined(__ppc64__) && ! defined(_SOFT_FLOAT) && ! defined(__NO_FPRS__)
        BOOST_TEST_EQ( get_fpscr() & 3u, 2u);
#endif
#if defined(__s390x__)
        BOOST_TEST_EQ( get_fpc() & 7u, 2u);
#endif
        trash_registers();
        t = ctx::jump_fcontext( t.fctx, nullptr);
    }
}

static void test_registers() {
    alignas(16) static char stack[ 64 * 1024];

    for ( std::size_t i = 0; i < 16; ++i) {
        isrc[ i] = 0x0123456789abcdefULL * ( i + 1) + i;
        dsrc[ i] = 1.5 * static_cast< double >( i + 1) + 0.25;
    }
    ctx::fcontext_t c = ctx::make_fcontext( stack + sizeof( stack), sizeof( stack), other);

    // No calls between loading the values and their last use: they may sit in any register
    // that the switch is not known to destroy (all vector registers are caller-saved, a call
    // would force them to the stack). Each value is loaded once from volatile memory, so the
    // compiler can not recompute it behind the switch.
#define BOOST_CONTEXT_TEST_LOAD(n) std::uint64_t a ## n = isrc[ n]; double d ## n = dsrc[ n];
    BOOST_CONTEXT_TEST_REGS(BOOST_CONTEXT_TEST_LOAD)
#undef BOOST_CONTEXT_TEST_LOAD

#if ( defined(__x86_64__) || defined(__i386__) ) && ! defined(BOOST_USE_TSX)
    set_mxcsr( main_mxcsr);
    set_cw( main_cw);
#endif
#if ( defined(__powerpc__) || defined(__ppc__) ) && ! defined(__powerpc64__) && ! defined(__ppc64__) && ! defined(_SOFT_FLOAT) && ! defined(__NO_FPRS__)
    set_fpscr_rn( 1u);
#endif
#if defined(__s390x__)
    std::uint32_t const saved_fpc = get_fpc();
    set_fpc( 1u);
#endif

    ctx::transfer_t t = ctx::jump_fcontext( c, nullptr);
    for ( int i = 0; i < 3; ++i) {
        t = ctx::jump_fcontext( t.fctx, nullptr);
    }

    // Bit n is set for a corrupted integer a<n>, bit n + 16 for a corrupted double d<n>.
#if ( defined(__powerpc64__) || defined(__ppc64__) ) && ! defined(__ELF__) && ! defined(BOOST_USE_INLINE_ASM)
    // The .S fcontext implementations for ppc64 XCOFF and Mach-O do not save f14-f31, so the
    // compiler may hold live doubles in clobbered FPRs across the switch.
# define BOOST_CONTEXT_TEST_CHECK_DOUBLE(n) static_cast< void >( d ## n);
#else
# define BOOST_CONTEXT_TEST_CHECK_DOUBLE(n) \
    bad |= static_cast< unsigned >( d ## n != dsrc[ n]) << ( n + 16);
#endif
    unsigned bad = 0;
#define BOOST_CONTEXT_TEST_CHECK(n) \
    bad |= static_cast< unsigned >( a ## n != isrc[ n]) << n; \
    BOOST_CONTEXT_TEST_CHECK_DOUBLE(n)
    BOOST_CONTEXT_TEST_REGS(BOOST_CONTEXT_TEST_CHECK)
#undef BOOST_CONTEXT_TEST_CHECK
#undef BOOST_CONTEXT_TEST_CHECK_DOUBLE
    BOOST_TEST_EQ( bad, 0u);

#if ( defined(__x86_64__) || defined(__i386__) ) && ! defined(BOOST_USE_TSX)
    BOOST_TEST_EQ( get_mxcsr(), main_mxcsr & mxcsr_control);
    BOOST_TEST_EQ( get_cw(), main_cw);
    // default environment for the rest of the process
    set_mxcsr( 0x1f80);
    set_cw( 0x037f);
#endif
#if ( defined(__powerpc__) || defined(__ppc__) ) && ! defined(__powerpc64__) && ! defined(__ppc64__) && ! defined(_SOFT_FLOAT) && ! defined(__NO_FPRS__)
    BOOST_TEST_EQ( get_fpscr() & 3u, 1u);
    set_fpscr_rn( 0u);
#endif
#if defined(__s390x__)
    BOOST_TEST_EQ( get_fpc() & 7u, 1u);
    set_fpc( saved_fpc);
#endif
}

#if ( defined(__x86_64__) || defined(__i386__) ) && ! defined(BOOST_USE_TSX)

// The inline-asm switch loads the control bits of MXCSR and the x87 control-word of the
// resumed context only where they differ from the values of the suspended context, each on
// its own: contexts that differ in one of the two values only.

static std::uint32_t fp_other_mxcsr;
static std::uint16_t fp_other_cw;

static void fp_other( ctx::transfer_t t) {
    set_mxcsr( fp_other_mxcsr);
    set_cw( fp_other_cw);
    for (;;) {
        BOOST_TEST_EQ( get_mxcsr(), fp_other_mxcsr & mxcsr_control);
        BOOST_TEST_EQ( get_cw(), fp_other_cw);
        t = ctx::jump_fcontext( t.fctx, nullptr);
    }
}

static void switch_with_fp_control( std::uint32_t mxcsr, std::uint16_t cw) {
    alignas(16) static char stack[ 64 * 1024];
    ctx::fcontext_t c = ctx::make_fcontext( stack + sizeof( stack), sizeof( stack), fp_other);
    set_mxcsr( mxcsr);
    set_cw( cw);
    for ( int i = 0; i < 3; ++i) {
        c = ctx::jump_fcontext( c, nullptr).fctx;
        BOOST_TEST_EQ( get_mxcsr(), mxcsr & mxcsr_control);
        BOOST_TEST_EQ( get_cw(), cw);
    }
}

static void test_fp_control_one_differs() {
    // MXCSR differs, the x87 control-word does not
    fp_other_mxcsr = other_mxcsr;
    fp_other_cw = 0x037f;
    switch_with_fp_control( main_mxcsr, 0x037f);
    // the x87 control-word differs, MXCSR does not
    fp_other_mxcsr = 0x1f80;
    fp_other_cw = other_cw;
    switch_with_fp_control( 0x1f80, main_cw);
    // default environment for the rest of the process
    set_mxcsr( 0x1f80);
    set_cw( 0x037f);
}

# if defined(BOOST_USE_INLINE_ASM)

// Of MXCSR the inline-asm switch keeps only the control bits per context. The exception
// flags are caller-saved: the resumed context gets those of the suspended context, whether
// the switch loads the control bits or not. The separately assembled functions restore all
// of MXCSR.

static const std::uint32_t mxcsr_ze = 0x04;     // division by zero
static const std::uint32_t mxcsr_pe = 0x20;     // inexact result

static std::uint32_t flags_other_control;

static std::uint32_t get_mxcsr_flags() {
    std::uint32_t v;
    __asm__ __volatile__( "stmxcsr %0" : "=m"( v) );
    return v & ~mxcsr_control;
}

static void flags_other( ctx::transfer_t t) {
    for (;;) {
        set_mxcsr( flags_other_control | mxcsr_ze);
        t = ctx::jump_fcontext( t.fctx, nullptr);
        BOOST_TEST_EQ( get_mxcsr(), flags_other_control);
        BOOST_TEST_EQ( get_mxcsr_flags(), mxcsr_pe);
    }
}

static void switch_with_mxcsr_flags( std::uint32_t control) {
    alignas(16) static char stack[ 64 * 1024];
    ctx::fcontext_t c = ctx::make_fcontext( stack + sizeof( stack), sizeof( stack), flags_other);
    set_mxcsr( control | mxcsr_pe);
    c = ctx::jump_fcontext( c, nullptr).fctx;
    for ( int i = 0; i < 3; ++i) {
        BOOST_TEST_EQ( get_mxcsr(), control);
        BOOST_TEST_EQ( get_mxcsr_flags(), mxcsr_ze);
        set_mxcsr( control | mxcsr_pe);
        c = ctx::jump_fcontext( c, nullptr).fctx;
    }
}

static void test_mxcsr_flags() {
    // the contexts differ in the flags only: MXCSR is not loaded
    flags_other_control = main_mxcsr & mxcsr_control;
    switch_with_mxcsr_flags( main_mxcsr & mxcsr_control);
    // the control bits differ as well: they are loaded with the flags of the suspended context
    flags_other_control = other_mxcsr & mxcsr_control;
    switch_with_mxcsr_flags( main_mxcsr & mxcsr_control);
    // default environment for the rest of the process
    set_mxcsr( 0x1f80);
}

# endif

#endif

#if ( defined(__powerpc__) || defined(__ppc__) ) && ! defined(__powerpc64__) && ! defined(__ppc64__) && ! defined(_SOFT_FLOAT) && ! defined(__NO_FPRS__) && defined(BOOST_USE_INLINE_ASM)

// Of the FPSCR the inline-asm switch compares only the control bits RN, NI and VE-XE (the
// least significant byte). Where they match, the resumed context gets the status and
// exception bits of the suspended context; where they differ, the switch loads the whole
// FPSCR of the resumed context, which keeps its own exception bits then.

static const std::uint32_t fpscr_zx = 0x84000000;     // FX, zero divide
static const std::uint32_t fpscr_xx = 0x82000000;     // FX, inexact

static std::uint32_t fpscr_other_value;
static std::uint32_t fpscr_other_expected;

static void set_fpscr( std::uint32_t v) {
    std::uint64_t const image = v;
    __asm__ __volatile__( "lfd " BOOST_CONTEXT_TEST_FPR(0) ", %0\n\tmtfsf 0xff, " BOOST_CONTEXT_TEST_FPR(0) : : "m"( image) : "fr0", "memory");
}

static void fpscr_other( ctx::transfer_t t) {
    for (;;) {
        set_fpscr( fpscr_other_value);
        t = ctx::jump_fcontext( t.fctx, nullptr);
        BOOST_TEST_EQ( get_fpscr(), fpscr_other_expected);
    }
}

static void switch_with_fpscr( std::uint32_t value, std::uint32_t expected) {
    alignas(16) static char stack[ 64 * 1024];
    ctx::fcontext_t c = ctx::make_fcontext( stack + sizeof( stack), sizeof( stack), fpscr_other);
    set_fpscr( value);
    c = ctx::jump_fcontext( c, nullptr).fctx;
    for ( int i = 0; i < 3; ++i) {
        BOOST_TEST_EQ( get_fpscr(), expected);
        set_fpscr( value);
        c = ctx::jump_fcontext( c, nullptr).fctx;
    }
}

static void test_fpscr_status() {
    // the contexts differ in the exception bits only: they pass from one context to the other
    fpscr_other_value = fpscr_xx | 1u;
    fpscr_other_expected = fpscr_zx | 1u;
    switch_with_fpscr( fpscr_zx | 1u, fpscr_xx | 1u);
    // the rounding modes differ as well: each context keeps its own FPSCR
    fpscr_other_value = fpscr_xx | 2u;
    fpscr_other_expected = fpscr_xx | 2u;
    switch_with_fpscr( fpscr_zx | 1u, fpscr_zx | 1u);
    // default environment for the rest of the process
    set_fpscr( 0u);
}

#endif

#if ( defined(__x86_64__) || defined(__i386__) ) && defined(BOOST_USE_TSX)

// With BOOST_USE_TSX a switch must not abort the RTM transaction it runs in: the TSX
// spinlocks of Boost.Fiber begin a transaction before fiber::resume_with() and end it in the
// function that resume_with() runs on the resumed fiber. The x86 switches therefore do not
// load MXCSR and the x87 control-word (fldcw aborts a transaction) and, in a translation
// unit compiled for AVX (b2 cxxflags=-mavx2), neither execute vzeroupper, which aborts one
// as well, nor make GCC insert one behind them (from -O2 on). Skipped where RTM is not
// available.

# include <cpuid.h>

// RTM is enumerated (CPUID.(EAX=7,ECX=0):EBX[11]) and does not abort every transaction
// (RTM_ALWAYS_ABORT, EDX[11])
static bool rtm_supported() {
    if ( __get_cpuid_max( 0, nullptr) < 7) {
        return false;
    }
    unsigned int a, b, c, d;
    __cpuid_count( 7, 0, a, b, c, d);
    static_cast< void >( a);
    static_cast< void >( c);
    return 0 != ( b & ( 1u << 11) ) && 0 == ( d & ( 1u << 11) );
}

// _xbegin() and _xend() without -mrtm: ~0u if the transaction has begun, otherwise the
// status it aborted with
static inline __attribute__(( always_inline )) unsigned int rtm_begin() {
    unsigned int status = ~0u;
    __asm__ __volatile__( "xbegin 1f\n1:" : "+a"( status) : : "memory");
    return status;
}

static inline __attribute__(( always_inline )) void rtm_end() {
    __asm__ __volatile__( "xend" : : : "memory");
}

static void rtm_other( ctx::transfer_t t) {
    for (;;) {
        t = ctx::jump_fcontext( t.fctx, nullptr);
    }
}

// runs on the resumed context: ends the transaction of the resuming context if that passed
// a counter of commits
static ctx::transfer_t rtm_commit( ctx::transfer_t t) {
    if ( nullptr != t.data) {
        rtm_end();
        ++ * static_cast< int * >( t.data);
    }
    return t;
}

// The transactions switch in these functions, which switch outside of a transaction first:
// a transaction that touches a page of code or stack for the first time aborts on the page
// fault, which is not handled then, so that every further attempt would abort as well.
static BOOST_NOINLINE ctx::fcontext_t jump_and_back( ctx::fcontext_t c) {
    return ctx::jump_fcontext( c, nullptr).fctx;
}

static BOOST_NOINLINE ctx::fcontext_t ontop_and_back( ctx::fcontext_t c, int * commits) {
    return ctx::ontop_fcontext( c, commits, rtm_commit).fctx;
}

static void test_switch_in_transaction() {
    if ( ! rtm_supported() ) {
        return;
    }
    alignas(16) static char stack[ 64 * 1024];
    ctx::fcontext_t c = ctx::make_fcontext( stack + sizeof( stack), sizeof( stack), rtm_other);
    c = jump_and_back( c);
    c = ontop_and_back( c, nullptr);
    // An interrupt aborts a transaction now and then, an instruction that aborts every
    // transaction it runs in lets none commit.
    int empty = 0, jump = 0, ontop = 0;
    for ( int i = 0; i < 1000; ++i) {
        if ( ~0u == rtm_begin() ) {
            rtm_end();
            ++empty;
        }
        // to the other context and back inside the transaction
        if ( ~0u == rtm_begin() ) {
            c = jump_and_back( c);
            rtm_end();
            ++jump;
        }
        // the other context ends the transaction (rtm_commit()) and switches back outside it
        if ( ~0u == rtm_begin() ) {
            c = ontop_and_back( c, & ontop);
        }
    }
    // RTM enumerated but not usable, for example under valgrind
    if ( 0 == empty) {
        return;
    }
    BOOST_TEST_GE( 2 * jump, empty);
    BOOST_TEST_GE( 2 * ontop, empty);
}

// With BOOST_USE_TSX the contexts of a thread share MXCSR and the x87 control-word: a switch
// neither saves nor loads them, so the resumed context goes on with the values that the
// suspended one had, also when it runs for the first time, where a switch that loads them
// would take the values that make_fcontext() stored. Both sides switch alternately with
// jump_fcontext() and ontop_fcontext(), this function with jump, ontop, ontop, jump, the
// other context with jump, ontop, jump, ontop, so that each pairing of the two is used.

static ctx::transfer_t pass_through( ctx::transfer_t t) {
    return t;
}

static ctx::fcontext_t switch_to( ctx::fcontext_t c, bool ontop) {
    return ontop ? ctx::ontop_fcontext( c, nullptr, pass_through).fctx
                 : ctx::jump_fcontext( c, nullptr).fctx;
}

static void shared_other( ctx::transfer_t t) {
    for ( unsigned i = 0;; ++i) {
        // the values that the resuming context set
        BOOST_TEST_EQ( get_mxcsr(), main_mxcsr & mxcsr_control);
        BOOST_TEST_EQ( get_cw(), main_cw);
        set_mxcsr( other_mxcsr);
        set_cw( other_cw);
        t.fctx = switch_to( t.fctx, 1u == ( i & 1u) );
    }
}

static void test_fp_control_shared() {
    std::uint32_t const saved_mxcsr = get_mxcsr();
    std::uint16_t const saved_cw = get_cw();
    alignas(16) static char stack[ 64 * 1024];
    // make_fcontext() stores the current values, which differ from those set below
    ctx::fcontext_t c = ctx::make_fcontext(
        stack + sizeof( stack), sizeof( stack), shared_other);
    for ( int i = 0; i < 8; ++i) {
        set_mxcsr( main_mxcsr);
        set_cw( main_cw);
        c = switch_to( c, 1 == ( i & 3) || 2 == ( i & 3) );
        // the values that the other context set
        BOOST_TEST_EQ( get_mxcsr(), other_mxcsr & mxcsr_control);
        BOOST_TEST_EQ( get_cw(), other_cw);
    }
    set_mxcsr( saved_mxcsr);
    set_cw( saved_cw);
}

#endif

#if defined(__arm__) || ( defined(__aarch64__) && ! defined(__ILP32__) ) || defined(__mips__) || \
    defined(__riscv) || defined(__loongarch64) || ( defined(__i386__) && defined(_WIN32) )

// Clang addresses the locals of a function that has a variable-sized object through a base
// pointer, r6 on arm, x19 on arm64, $23 on mips, s1 on riscv64, $s8 on loongarch64 and esi on
// i386, if a local is over-aligned or (arm, arm64) the frame is large (arm64: 256 bytes of
// locals, Thumb-2: 128 bytes). other() leaves garbage in that register (trash_registers()),
// so the switch has to restore it; otherwise the locals are lost or the test crashes.

// not a constant, so that the allocation is a variable-sized object
static volatile std::size_t alloca_size = 37;

// keeps the pointers and the contents of the arrays in memory
static BOOST_NOINLINE void escape( void * p, void * q) {
    __asm__ __volatile__( "" : : "r"( p), "r"( q) : "memory");
}

static bool filled( char const * p, std::size_t n, char c) {
    for ( std::size_t i = 0; i < n; ++i) {
        if ( p[ i] != c) {
            return false;
        }
    }
    return true;
}

static BOOST_NOINLINE bool switch_with_large_frame( ctx::fcontext_t & c) {
    std::size_t const n = alloca_size;
    char * p = static_cast< char * >( __builtin_alloca( n) );
    char buf[ 512];
    for ( std::size_t i = 0; i < n; ++i) {
        p[ i] = 'p';
    }
    for ( std::size_t i = 0; i < sizeof( buf); ++i) {
        buf[ i] = 'b';
    }
    escape( p, buf);
    c = ctx::jump_fcontext( c, nullptr).fctx;
    escape( p, buf);
    return filled( p, n, 'p') && filled( buf, sizeof( buf), 'b');
}

static BOOST_NOINLINE bool switch_with_realigned_frame( ctx::fcontext_t & c) {
    std::size_t const n = alloca_size;
    char * p = static_cast< char * >( __builtin_alloca( n) );
    // GCC 8 ignores alignas( 64) for a local (mips, arm, arm64), but not the attribute
    char buf[ 64] __attribute__(( aligned( 64) ));
    for ( std::size_t i = 0; i < n; ++i) {
        p[ i] = 'p';
    }
    for ( std::size_t i = 0; i < sizeof( buf); ++i) {
        buf[ i] = 'b';
    }
    escape( p, buf);
    c = ctx::jump_fcontext( c, nullptr).fctx;
    escape( p, buf);
    return 0 == reinterpret_cast< std::uintptr_t >( buf) % 64 &&
           filled( p, n, 'p') && filled( buf, sizeof( buf), 'b');
}

static void test_base_pointer() {
    alignas(16) static char stack[ 64 * 1024];
    ctx::fcontext_t c = ctx::make_fcontext( stack + sizeof( stack), sizeof( stack), other);
    BOOST_TEST( switch_with_large_frame( c) );
    BOOST_TEST( switch_with_realigned_frame( c) );
}

#endif

#if defined(BOOST_USE_INLINE_ASM) && defined(__sparc__) && defined(__arch64__)

// A function that switches and makes no call. Clang gives such a function no argument slots,
// so sp + 2047 + 128 is the register save area of its caller there, which `flushw` has just
// filled. A switch that kept its context-data in the argument slots of the enclosing frame
// overwrote the saved l0-l3 of the caller: they came back with fp, i7, the resume address and
// l7 of the switching function.

// the switch alone, without the call of the ontop function behind it
static BOOST_NOINLINE ctx::fcontext_t switch_without_calls( ctx::fcontext_t c) {
    void * vp = nullptr;
    ctx::transfer_t (* fn)( ctx::transfer_t) = nullptr;
    return ctx::inline_switch( c, vp, fn);
}

// keeps the 16 values in the registers of its window across the call
static BOOST_NOINLINE std::uint64_t sum_across_switch( ctx::fcontext_t & c) {
#define BOOST_CONTEXT_TEST_LOAD(n) std::uint64_t const a ## n = isrc[ n];
    BOOST_CONTEXT_TEST_REGS(BOOST_CONTEXT_TEST_LOAD)
#undef BOOST_CONTEXT_TEST_LOAD
    c = switch_without_calls( c);
    std::uint64_t sum = 0;
#define BOOST_CONTEXT_TEST_SUM(n) sum += ( n + 1) * a ## n;
    BOOST_CONTEXT_TEST_REGS(BOOST_CONTEXT_TEST_SUM)
#undef BOOST_CONTEXT_TEST_SUM
    return sum;
}

static void test_frame_without_calls() {
    alignas(16) static char stack[ 64 * 1024];
    ctx::fcontext_t c = ctx::make_fcontext( stack + sizeof( stack), sizeof( stack), other);
    std::uint64_t expected = 0;
    for ( std::size_t i = 0; i < 16; ++i) {
        expected += ( i + 1) * isrc[ i];
    }
    for ( int i = 0; i < 3; ++i) {
        BOOST_TEST_EQ( sum_across_switch( c), expected);
    }
}

#endif

#if defined(__s390x__) && ( defined(__VX__) || defined(__clang__) )

// Vector registers on s390x. f0-f15 are the leftmost halves of v0-v15, v16-v31 come with
// the vector facility; a function compiled for it keeps values in all of them. Clang also
// inlines the switch into a function that enables the vector facility with a target
// attribute in a translation unit without it. GCC refuses to, so with GCC the test needs a
// translation unit compiled for the vector facility (-march=z13 or later).

# include <sys/auxv.h>

# if defined(__VX__)
#  define BOOST_CONTEXT_TEST_VX
# else
#  define BOOST_CONTEXT_TEST_VX __attribute__(( target( "arch=z13") ))
# endif

typedef std::uint64_t boost_context_test_v2du __attribute__(( vector_size( 16) ));

static volatile std::uint64_t vsrc[ 14];

// not a constant, so that the loops below stay loops
static volatile int vector_rounds = 5;

// what another context could have left behind in the vector registers
BOOST_CONTEXT_TEST_VX static void vector_other( ctx::transfer_t t) {
    for (;;) {
        __asm__ __volatile__(
            "vgbm  %%v0, 65535\n\t"
            "vgbm  %%v1, 65535\n\t"
            "vgbm  %%v2, 65535\n\t"
            "vgbm  %%v3, 65535\n\t"
            "vgbm  %%v4, 65535\n\t"
            "vgbm  %%v5, 65535\n\t"
            "vgbm  %%v6, 65535\n\t"
            "vgbm  %%v7, 65535\n\t"
            "vgbm  %%v8, 65535\n\t"
            "vgbm  %%v9, 65535\n\t"
            "vgbm  %%v10, 65535\n\t"
            "vgbm  %%v11, 65535\n\t"
            "vgbm  %%v12, 65535\n\t"
            "vgbm  %%v13, 65535\n\t"
            "vgbm  %%v14, 65535\n\t"
            "vgbm  %%v15, 65535\n\t"
            "vgbm  %%v16, 65535\n\t"
            "vgbm  %%v17, 65535\n\t"
            "vgbm  %%v18, 65535\n\t"
            "vgbm  %%v19, 65535\n\t"
            "vgbm  %%v20, 65535\n\t"
            "vgbm  %%v21, 65535\n\t"
            "vgbm  %%v22, 65535\n\t"
            "vgbm  %%v23, 65535\n\t"
            "vgbm  %%v24, 65535\n\t"
            "vgbm  %%v25, 65535\n\t"
            "vgbm  %%v26, 65535\n\t"
            "vgbm  %%v27, 65535\n\t"
            "vgbm  %%v28, 65535\n\t"
            "vgbm  %%v29, 65535\n\t"
            "vgbm  %%v30, 65535\n\t"
            "vgbm  %%v31, 65535"
            :
            :
            : "f0", "f1", "f2", "f3", "f4", "f5", "f6", "f7", "f8", "f9", "f10", "f11",
              "f12", "f13", "f14", "f15", "v16", "v17", "v18", "v19", "v20", "v21", "v22",
              "v23", "v24", "v25", "v26", "v27", "v28", "v29", "v30", "v31");
        t = ctx::jump_fcontext( t.fctx, nullptr);
    }
}

#define BOOST_CONTEXT_TEST_VECTOR_LOAD \
    boost_context_test_v2du const k = { vsrc[ 0], vsrc[ 1] }; \
    boost_context_test_v2du a0 = { vsrc[ 2], vsrc[ 3] }, a1 = { vsrc[ 4], vsrc[ 5] }; \
    boost_context_test_v2du a2 = { vsrc[ 6], vsrc[ 7] }, a3 = { vsrc[ 8], vsrc[ 9] }; \
    boost_context_test_v2du a4 = { vsrc[ 10], vsrc[ 11] }, a5 = { vsrc[ 12], vsrc[ 13] };
#define BOOST_CONTEXT_TEST_VECTOR_STEP \
    a0 += a1 ^ k; a1 += a2 ^ k; a2 += a3 ^ k; a3 += a4 ^ k; a4 += a5 ^ k; a5 += a0 ^ k;
#define BOOST_CONTEXT_TEST_VECTOR_SUM \
    boost_context_test_v2du const s = ( a0 ^ a1) + ( a2 ^ a3) + ( a4 ^ a5); \
    return s[ 0] ^ s[ 1];

// six vectors updated in a loop that switches in every iteration: the compiler keeps them
// in vector registers across the switch
BOOST_CONTEXT_TEST_VX static BOOST_NOINLINE std::uint64_t vector_loop( ctx::fcontext_t & c, int n) {
    BOOST_CONTEXT_TEST_VECTOR_LOAD
    for ( int i = 0; i < n; ++i) {
        BOOST_CONTEXT_TEST_VECTOR_STEP
        c = ctx::jump_fcontext( c, nullptr).fctx;
    }
    BOOST_CONTEXT_TEST_VECTOR_SUM
}

// the same loop without the switch
BOOST_CONTEXT_TEST_VX static BOOST_NOINLINE std::uint64_t vector_loop_reference( int n) {
    BOOST_CONTEXT_TEST_VECTOR_LOAD
    for ( int i = 0; i < n; ++i) {
        BOOST_CONTEXT_TEST_VECTOR_STEP
        __asm__ __volatile__( "" : : : "memory");
    }
    BOOST_CONTEXT_TEST_VECTOR_SUM
}

#undef BOOST_CONTEXT_TEST_VECTOR_LOAD
#undef BOOST_CONTEXT_TEST_VECTOR_STEP
#undef BOOST_CONTEXT_TEST_VECTOR_SUM

static void test_vector_registers() {
    // the vector facility is optional before z13
# if defined(HWCAP_S390_VX)
    unsigned long const vx = HWCAP_S390_VX;
# else
    unsigned long const vx = 2048;
# endif
    if ( 0 == ( getauxval( AT_HWCAP) & vx) ) {
        return;
    }
    for ( std::size_t i = 0; i < 14; ++i) {
        vsrc[ i] = 0x0123456789abcdefULL * ( i + 3) + i;
    }
    alignas(16) static char stack[ 64 * 1024];
    ctx::fcontext_t c = ctx::make_fcontext( stack + sizeof( stack), sizeof( stack), vector_other);
    c = ctx::jump_fcontext( c, nullptr).fctx;
    int const n = vector_rounds;
    BOOST_TEST_EQ( vector_loop( c, n), vector_loop_reference( n) );
}

# undef BOOST_CONTEXT_TEST_VX

#endif

#if ( defined(__powerpc64__) || defined(__ppc64__) ) && defined(__ELF__)

// The callee-saved floating-point and vector registers of ppc64 ELF: f14-f31 and, with
// AltiVec, v20-v31. A function keeps the doubles and vectors that are live across a switch in
// them. Both sides switch alternately with jump_fcontext() and ontop_fcontext(): the loops
// below with jump, ontop, ontop, jump, the other context with jump, ontop, jump, ontop, so
// that each of the two functions restores what either of them saved. The values change in
// every round, so that a register restored from a slot that still holds the value of an
// earlier round is detected as well.

// not a constant, so that the loops below stay loops; two rounds of the four switches
static volatile int callee_saved_rounds = 8;

static ctx::transfer_t pass_through( ctx::transfer_t t) {
    return t;
}

static ctx::fcontext_t switch_to( ctx::fcontext_t c, bool ontop) {
    return ontop ? ctx::ontop_fcontext( c, nullptr, pass_through).fctx
                 : ctx::jump_fcontext( c, nullptr).fctx;
}

// what another context could have left behind in the registers
static void callee_saved_other( ctx::transfer_t t) {
    for ( unsigned i = 0;; ++i) {
        trash_registers();
#if defined(__ALTIVEC__)
        __asm__ __volatile__(
            "vspltisw %%v0, -1\n\t"
            "vspltisw %%v1, -1\n\t"
            "vspltisw %%v2, -1\n\t"
            "vspltisw %%v3, -1\n\t"
            "vspltisw %%v4, -1\n\t"
            "vspltisw %%v5, -1\n\t"
            "vspltisw %%v6, -1\n\t"
            "vspltisw %%v7, -1\n\t"
            "vspltisw %%v8, -1\n\t"
            "vspltisw %%v9, -1\n\t"
            "vspltisw %%v10, -1\n\t"
            "vspltisw %%v11, -1\n\t"
            "vspltisw %%v12, -1\n\t"
            "vspltisw %%v13, -1\n\t"
            "vspltisw %%v14, -1\n\t"
            "vspltisw %%v15, -1\n\t"
            "vspltisw %%v16, -1\n\t"
            "vspltisw %%v17, -1\n\t"
            "vspltisw %%v18, -1\n\t"
            "vspltisw %%v19, -1\n\t"
            "vspltisw %%v20, -1\n\t"
            "vspltisw %%v21, -1\n\t"
            "vspltisw %%v22, -1\n\t"
            "vspltisw %%v23, -1\n\t"
            "vspltisw %%v24, -1\n\t"
            "vspltisw %%v25, -1\n\t"
            "vspltisw %%v26, -1\n\t"
            "vspltisw %%v27, -1\n\t"
            "vspltisw %%v28, -1\n\t"
            "vspltisw %%v29, -1\n\t"
            "vspltisw %%v30, -1\n\t"
            "vspltisw %%v31, -1"
            :
            :
            : "v0", "v1", "v2", "v3", "v4", "v5", "v6", "v7", "v8", "v9", "v10", "v11",
              "v12", "v13", "v14", "v15", "v16", "v17", "v18", "v19", "v20", "v21", "v22",
              "v23", "v24", "v25", "v26", "v27", "v28", "v29", "v30", "v31");
#endif
        t.fctx = switch_to( t.fctx, 1u == ( i & 1u) );
    }
}

// d0-d17: eighteen doubles, as many as there are callee-saved floating-point registers
#define BOOST_CONTEXT_TEST_DOUBLES(X) \
    X(0, 1) X(1, 2) X(2, 3) X(3, 4) X(4, 5) X(5, 6) X(6, 7) X(7, 8) X(8, 9) X(9, 10) \
    X(10, 11) X(11, 12) X(12, 13) X(13, 14) X(14, 15) X(15, 16) X(16, 17) X(17, 0)
#define BOOST_CONTEXT_TEST_DOUBLE_LOAD(n, m) double d ## n = fsrc[ n];
#define BOOST_CONTEXT_TEST_DOUBLE_STEP(n, m) d ## n += d ## m;
#define BOOST_CONTEXT_TEST_DOUBLE_STORE(n, m) out[ n] = d ## n;

static volatile double fsrc[ 18];

static BOOST_NOINLINE void double_loop( ctx::fcontext_t & c, int n, double * out) {
    BOOST_CONTEXT_TEST_DOUBLES(BOOST_CONTEXT_TEST_DOUBLE_LOAD)
    for ( int i = 0; i < n; ++i) {
        BOOST_CONTEXT_TEST_DOUBLES(BOOST_CONTEXT_TEST_DOUBLE_STEP)
        c = switch_to( c, 1 == ( i & 3) || 2 == ( i & 3) );
    }
    BOOST_CONTEXT_TEST_DOUBLES(BOOST_CONTEXT_TEST_DOUBLE_STORE)
}

// the same loop without the switches
static BOOST_NOINLINE void double_loop_reference( int n, double * out) {
    BOOST_CONTEXT_TEST_DOUBLES(BOOST_CONTEXT_TEST_DOUBLE_LOAD)
    for ( int i = 0; i < n; ++i) {
        BOOST_CONTEXT_TEST_DOUBLES(BOOST_CONTEXT_TEST_DOUBLE_STEP)
        __asm__ __volatile__( "" : : : "memory");
    }
    BOOST_CONTEXT_TEST_DOUBLES(BOOST_CONTEXT_TEST_DOUBLE_STORE)
}

#undef BOOST_CONTEXT_TEST_DOUBLES
#undef BOOST_CONTEXT_TEST_DOUBLE_LOAD
#undef BOOST_CONTEXT_TEST_DOUBLE_STEP
#undef BOOST_CONTEXT_TEST_DOUBLE_STORE

static void test_double_registers() {
    for ( std::size_t i = 0; i < 18; ++i) {
        fsrc[ i] = 1.5 * static_cast< double >( i + 1) + 0.25;
    }
    alignas(16) static char stack[ 64 * 1024];
    ctx::fcontext_t c = ctx::make_fcontext(
        stack + sizeof( stack), sizeof( stack), callee_saved_other);
    c = ctx::jump_fcontext( c, nullptr).fctx;
    int const n = callee_saved_rounds;
    double out[ 18];
    double ref[ 18];
    double_loop( c, n, out);
    double_loop_reference( n, ref);
    // bit n is set for a corrupted d<n>
    unsigned bad = 0;
    for ( std::size_t i = 0; i < 18; ++i) {
        bad |= static_cast< unsigned >( out[ i] != ref[ i]) << i;
    }
    BOOST_TEST_EQ( bad, 0u);
}

#if defined(__ALTIVEC__)

typedef std::uint32_t boost_context_test_v4su __attribute__(( vector_size( 16) ));

static volatile std::uint32_t vsrc[ 48];

// k and a0-a10: twelve vectors, as many as there are callee-saved vector registers
#define BOOST_CONTEXT_TEST_VECTORS(X) \
    X(0, 1) X(1, 2) X(2, 3) X(3, 4) X(4, 5) X(5, 6) X(6, 7) X(7, 8) X(8, 9) X(9, 10) X(10, 0)
#define BOOST_CONTEXT_TEST_VECTOR_LOAD1(n, m) \
    boost_context_test_v4su a ## n = { \
        vsrc[ 4 * n + 4], vsrc[ 4 * n + 5], vsrc[ 4 * n + 6], vsrc[ 4 * n + 7] };
#define BOOST_CONTEXT_TEST_VECTOR_LOAD \
    boost_context_test_v4su const k = { vsrc[ 0], vsrc[ 1], vsrc[ 2], vsrc[ 3] }; \
    BOOST_CONTEXT_TEST_VECTORS(BOOST_CONTEXT_TEST_VECTOR_LOAD1)
#define BOOST_CONTEXT_TEST_VECTOR_STEP1(n, m) a ## n += a ## m ^ k;
#define BOOST_CONTEXT_TEST_VECTOR_STEP \
    BOOST_CONTEXT_TEST_VECTORS(BOOST_CONTEXT_TEST_VECTOR_STEP1)
#define BOOST_CONTEXT_TEST_VECTOR_SUM1(n, m) s += a ## n ^ ( a ## m + k);
#define BOOST_CONTEXT_TEST_VECTOR_SUM \
    boost_context_test_v4su s = k; \
    BOOST_CONTEXT_TEST_VECTORS(BOOST_CONTEXT_TEST_VECTOR_SUM1) \
    return s[ 0] ^ s[ 1] ^ s[ 2] ^ s[ 3];

static BOOST_NOINLINE std::uint32_t vector_loop( ctx::fcontext_t & c, int n) {
    BOOST_CONTEXT_TEST_VECTOR_LOAD
    for ( int i = 0; i < n; ++i) {
        BOOST_CONTEXT_TEST_VECTOR_STEP
        c = switch_to( c, 1 == ( i & 3) || 2 == ( i & 3) );
    }
    BOOST_CONTEXT_TEST_VECTOR_SUM
}

// the same loop without the switches
static BOOST_NOINLINE std::uint32_t vector_loop_reference( int n) {
    BOOST_CONTEXT_TEST_VECTOR_LOAD
    for ( int i = 0; i < n; ++i) {
        BOOST_CONTEXT_TEST_VECTOR_STEP
        __asm__ __volatile__( "" : : : "memory");
    }
    BOOST_CONTEXT_TEST_VECTOR_SUM
}

#undef BOOST_CONTEXT_TEST_VECTORS
#undef BOOST_CONTEXT_TEST_VECTOR_LOAD1
#undef BOOST_CONTEXT_TEST_VECTOR_LOAD
#undef BOOST_CONTEXT_TEST_VECTOR_STEP1
#undef BOOST_CONTEXT_TEST_VECTOR_STEP
#undef BOOST_CONTEXT_TEST_VECTOR_SUM1
#undef BOOST_CONTEXT_TEST_VECTOR_SUM

static void test_vector_registers() {
    for ( std::size_t i = 0; i < 48; ++i) {
        vsrc[ i] = 0x01234567u * static_cast< std::uint32_t >( i + 3) +
                   static_cast< std::uint32_t >( i);
    }
    alignas(16) static char stack[ 64 * 1024];
    ctx::fcontext_t c = ctx::make_fcontext(
        stack + sizeof( stack), sizeof( stack), callee_saved_other);
    c = ctx::jump_fcontext( c, nullptr).fctx;
    int const n = callee_saved_rounds;
    BOOST_TEST_EQ( vector_loop( c, n), vector_loop_reference( n) );
}

#endif

#endif

#undef BOOST_CONTEXT_TEST_GPR
#undef BOOST_CONTEXT_TEST_FPR

int main() {
    test_registers();
#if ( defined(__x86_64__) || defined(__i386__) ) && ! defined(BOOST_USE_TSX)
    test_fp_control_one_differs();
# if defined(BOOST_USE_INLINE_ASM)
    test_mxcsr_flags();
# endif
#endif
#if ( defined(__powerpc__) || defined(__ppc__) ) && ! defined(__powerpc64__) && ! defined(__ppc64__) && ! defined(_SOFT_FLOAT) && ! defined(__NO_FPRS__) && defined(BOOST_USE_INLINE_ASM)
    test_fpscr_status();
#endif
#if ( defined(__x86_64__) || defined(__i386__) ) && defined(BOOST_USE_TSX)
    test_switch_in_transaction();
    test_fp_control_shared();
#endif
#if defined(__arm__) || ( defined(__aarch64__) && ! defined(__ILP32__) ) || defined(__mips__) || \
    defined(__riscv) || defined(__loongarch64) || ( defined(__i386__) && defined(_WIN32) )
    test_base_pointer();
#endif
#if defined(BOOST_USE_INLINE_ASM) && defined(__sparc__) && defined(__arch64__)
    test_frame_without_calls();
#endif
#if defined(__s390x__) && ( defined(__VX__) || defined(__clang__) )
    test_vector_registers();
#endif
#if ( defined(__powerpc64__) || defined(__ppc64__) ) && defined(__ELF__)
    test_double_registers();
# if defined(__ALTIVEC__)
    test_vector_registers();
# endif
#endif
    return boost::report_errors();
}

#else

int main() { return 0; }

#endif
