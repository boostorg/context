
//          Copyright 2026.
// Distributed under the Boost Software License, Version 1.0.
//    (See accompanying file LICENSE_1_0.txt or copy at
//          http://www.boost.org/LICENSE_1_0.txt)

// Platform check for the inline assembly implementation: SysV ELF on Linux with a supported
// architecture and compiler. Mirrors the #error conditions at the top of
// boost/context/detail/fcontext_inline.hpp and the architecture headers without including
// any Boost header, so that a compile error in the implementation itself makes the
// inline-asm tests fail to build instead of silently disabling them.

#if ! defined(BOOST_USE_INLINE_ASM)
# error "BOOST_USE_INLINE_ASM is not defined"
#endif

#if ! defined(__linux__) || ! defined(__ELF__)
# error "inline assembly context switch requires SysV ELF on Linux"
#endif

#if defined(__x86_64__) && ! defined(__ILP32__)
#elif defined(__i386__)
#elif defined(__powerpc64__)
#elif defined(__powerpc__)
#elif defined(__riscv) && ( __riscv_xlen == 64)
#elif defined(__s390x__)
#elif defined(__sparc__) && defined(__arch64__)
#elif defined(__alpha__)
#elif defined(__loongarch64)
#else
# error "inline assembly context switch requires a supported architecture"
#endif

#if defined(__alpha__) && defined(__clang__)
# error "inline assembly context switch on alpha requires GCC"
#endif

#if defined(__loongarch64)
# if defined(__clang__)
#  if __clang_major__ < 16
#   error "inline assembly context switch on loongarch64 requires Clang >= 16"
#  endif
# elif defined(__GNUC__)
#  if __GNUC__ < 12
#   error "inline assembly context switch on loongarch64 requires GCC >= 12"
#  endif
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

#if defined(__CET__) && ( __CET__ & 2) && defined(SHADOW_STACK_SYSCALL)
# error "inline assembly context switch does not support CET shadow stack"
#endif

int main() {}
