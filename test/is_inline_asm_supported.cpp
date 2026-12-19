
//          Copyright Oliver Kowalke 2026.
// Distributed under the Boost Software License, Version 1.0.
//    (See accompanying file LICENSE_1_0.txt or copy at
//          http://www.boost.org/LICENSE_1_0.txt)

// Platform check for the inline assembly implementation: ELF architectures, Apple
// arm64/x86_64/ppc/ppc64, AIX and Windows arm64/x86_64/i386 with a supported compiler.
// Mirrors the #error conditions at the top of
// boost/context/detail/fcontext_inline.hpp and the architecture headers without
// including any Boost header, so that a compile error in the implementation itself makes
// the inline-asm tests fail to build instead of silently disabling them.

#if ! defined(BOOST_USE_INLINE_ASM)
# error "BOOST_USE_INLINE_ASM is not defined"
#endif

#if defined(__ELF__)
# if defined(__x86_64__) && ! defined(__ILP32__)
# elif defined(__x86_64__)
# elif defined(__i386__)
# elif defined(__powerpc64__)
# elif defined(__powerpc__)
# elif defined(__riscv) && ( __riscv_xlen == 64)
# elif defined(__s390x__)
# elif defined(__sparc__) && defined(__arch64__)
# elif defined(__alpha__)
# elif defined(__loongarch64)
# elif defined(__mips__)
#  if ! ( ( defined(_ABIO32) && ( _MIPS_SIM == _ABIO32) ) || ( defined(_ABI64) && ( _MIPS_SIM == _ABI64) ) )
#   error "inline assembly context switch on mips requires the o32 or n64 ABI"
#  endif
#  if defined(__mips16) || defined(__mips_micromips)
#   error "inline assembly context switch on mips does not support MIPS16 or microMIPS"
#  endif
# elif defined(__aarch64__) && ! defined(__ILP32__)
# elif defined(__arm__)
#  if ! defined(__ARM_ARCH) || __ARM_ARCH < 5
#   error "inline assembly context switch on arm requires ARMv5 or later"
#  endif
#  if defined(__thumb__) && ! defined(__thumb2__)
#   error "inline assembly context switch on arm does not support Thumb-1"
#  endif
#  if ! ( defined(__VFP_FP__) || defined(__SOFTFP__) )
#   error "inline assembly context switch on arm requires a supported floating-point ABI"
#  endif
# else
#  error "inline assembly context switch requires a supported architecture"
# endif
#elif defined(__APPLE__) && defined(__MACH__) && defined(__aarch64__) && ! defined(__ILP32__)
# if ! defined(__clang__)
#  error "inline assembly context switch on Apple arm64 requires Clang"
# endif
#elif defined(__APPLE__) && defined(__MACH__) && defined(__x86_64__) && ! defined(__ILP32__)
#elif defined(__APPLE__) && defined(__MACH__) && ( defined(__ppc__) || defined(__ppc64__) )
# if defined(__clang__)
#  error "inline assembly context switch on Apple PowerPC requires GCC"
# endif
#elif defined(_AIX)
#elif ( defined(_WIN32) || defined(__CYGWIN__) ) && defined(__x86_64__) && ! defined(__ILP32__)
#elif defined(_WIN32) && defined(__aarch64__) && ! defined(__ILP32__)
# if ! defined(__clang__)
#  error "inline assembly context switch on Windows arm64 requires Clang"
# endif
#elif defined(_WIN32) && defined(__i386__)
#else
# error "inline assembly context switch requires ELF, Apple arm64/x86_64/ppc/ppc64, AIX or Windows arm64/x86_64/i386"
#endif

#if defined(__alpha__) && defined(__clang__)
# error "inline assembly context switch on alpha requires GCC"
#endif

#if defined(__loongarch64)
# if defined(__clang__)
#  if __clang_major__ < 17
#   error "inline assembly context switch on loongarch64 requires Clang >= 17"
#  endif
# elif defined(__GNUC__)
#  if __GNUC__ < 12
#   error "inline assembly context switch on loongarch64 requires GCC >= 12"
#  endif
# endif
#endif

#if defined(__sparc__) && defined(__arch64__) && defined(__clang__)
# if __clang_major__ < 15
#  error "inline assembly context switch on sparc64 requires Clang >= 15"
# endif
#endif

#if defined(__clang__)
# if __clang_major__ < 12
#  error "inline assembly context switch requires Clang >= 12"
# endif
#elif defined(__GNUC__)
# if __GNUC__ < 10
#  error "inline assembly context switch requires GCC >= 10"
# endif
#else
# error "inline assembly context switch requires GCC or Clang"
#endif

// x86 ELF: -fcf-protection=return and =full are rejected by the inline switch
#if defined(__ELF__) && defined(__CET__) && ( __CET__ & 2)
# error "inline assembly context switch does not support CET shadow stack"
#endif

// riscv64: -fcf-protection=return and =full with Zicfiss are rejected by the inline switch
#if defined(__riscv_shadow_stack)
# error "inline assembly context switch does not support the Zicfiss shadow stack"
#endif

int main() {}
