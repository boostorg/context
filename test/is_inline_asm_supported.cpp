
//          Copyright 2026.
// Distributed under the Boost Software License, Version 1.0.
//    (See accompanying file LICENSE_1_0.txt or copy at
//          http://www.boost.org/LICENSE_1_0.txt)

// Platform check for the inline assembly implementation: x86_64 SysV ELF on Linux with
// GCC >= 10 or Clang >= 12 and no CET shadow stack. Mirrors the #error conditions at the
// top of boost/context/detail/fcontext_x86_64_sysv_elf_inline.hpp without including any
// Boost header, so that a compile error in the implementation itself makes the
// inline-asm tests fail to build instead of silently disabling them.

#if ! defined(BOOST_USE_INLINE_ASM)
# error "BOOST_USE_INLINE_ASM is not defined"
#endif

#if ! defined(__linux__) || ! defined(__x86_64__) || defined(__ILP32__) || ! defined(__ELF__)
# error "inline assembly context switch requires x86_64 SysV ELF on Linux"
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
