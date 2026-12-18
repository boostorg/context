
//          Copyright Oliver Kowalke 2026.
// Distributed under the Boost Software License, Version 1.0.
//    (See accompanying file LICENSE_1_0.txt or copy at
//          http://www.boost.org/LICENSE_1_0.txt)

// Compile-fail guard test for context-impl=inline-asm. Selected by the supported
// platform probe and built with Boost.Build's compile-fail rule: the preprocessor
// state below must make including fcontext.hpp fail on every supported target.
//   arm64:          define __ILP32__
//   ARM32 targets:  force the Thumb-1 macros
//   i386:           set the CET shadow-stack bit of __CET__ (ELF)
//   x32:            set the CET shadow-stack bit of __CET__
//   x86_64 LP64:    set the CET shadow-stack bit of __CET__
//   i386 Windows:   undefine _WIN32
//   AIX:            undefine _AIX
//   Apple PowerPC:  undefine __ppc__ and __ppc64__
//   mips:           define __mips16
//   riscv64:        define __riscv_shadow_stack (Zicfiss shadow stack)
//   other supported ELF architectures: invalidate their architecture macro so the
//                   dispatcher's unsupported-architecture guard fires.

#if ! defined(BOOST_USE_INLINE_ASM)
# define BOOST_USE_INLINE_ASM 1
#endif

// Pre-include the configuration headers so the mutated architecture macros are only
// observed by the inline assembly guards, not by the platform standard library.
#include <boost/config.hpp>
#include <boost/cstdint.hpp>
#include <boost/context/detail/config.hpp>

#if defined(__ELF__)
# if defined(__arm__)
#  if ! defined(__thumb__)
#   define __thumb__ 1
#  endif
#  undef __thumb2__
# elif defined(__x86_64__) && defined(__ILP32__)
#  undef __CET__
#  define __CET__ 2
# elif defined(__x86_64__)
#  undef __CET__
#  define __CET__ 2
# elif defined(__aarch64__)
#  if ! defined(__ILP32__)
#   define __ILP32__ 1
#  endif
# elif defined(__i386__)
#  undef __CET__
#  define __CET__ 2
# elif defined(__powerpc64__) || defined(__powerpc__)
#  undef __powerpc64__
#  undef __powerpc__
# elif defined(__riscv)
#  if ! defined(__riscv_shadow_stack)
#   define __riscv_shadow_stack 1
#  endif
# elif defined(__s390x__)
#  undef __s390x__
# elif defined(__sparc__)
#  undef __sparc__
#  undef __arch64__
# elif defined(__alpha__)
#  undef __alpha__
# elif defined(__loongarch64)
#  undef __loongarch64
# elif defined(__mips__)
#  define __mips16 1
# endif
#elif defined(__APPLE__) && defined(__MACH__) && ( defined(__ppc__) || defined(__ppc64__) )
# undef __ppc__
# undef __ppc64__
#elif defined(__APPLE__) && defined(__MACH__) && ( defined(__aarch64__) || defined(__x86_64__) )
# define __ILP32__ 1
#elif ( defined(_WIN32) || defined(__CYGWIN__) ) && ( defined(__aarch64__) || defined(__x86_64__) )
# define __ILP32__ 1
#elif defined(_WIN32) && defined(__i386__)
# undef _WIN32
#elif defined(_AIX)
# undef _AIX
#else
# error "compile-fail guard test requires a supported inline assembly platform"
#endif

#include <boost/context/detail/fcontext.hpp>

int main() {}
