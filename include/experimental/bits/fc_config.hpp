
//          Copyright Oliver Kowalke 2014.
// Distributed under the Boost Software License, Version 1.0.
//    (See accompanying file LICENSE_1_0.txt or copy at
//          http://www.boost.org/LICENSE_1_0.txt)

#ifndef BOOST_CONTEXT_DETAIL_CONFIG_H
#define BOOST_CONTEXT_DETAIL_CONFIG_H

#include <cstddef>

#ifdef BOOST_CONTEXT_DECL
# undef BOOST_CONTEXT_DECL
#endif

// a shared library exports its functions (ELF: default visibility, PE: DLL export); code
// that uses the DLL imports them
#if (defined(BOOST_ALL_DYN_LINK) || defined(BOOST_CONTEXT_DYN_LINK) ) && ! defined(BOOST_CONTEXT_STATIC_LINK)
# if defined(BOOST_CONTEXT_SOURCE)
#  if defined(_WIN32) || defined(__CYGWIN__)
#   define BOOST_CONTEXT_DECL __attribute__((__dllexport__))
#  else
#   define BOOST_CONTEXT_DECL __attribute__((__visibility__("default")))
#  endif
#  define BOOST_CONTEXT_BUILD_DLL
# elif defined(_WIN32) || defined(__CYGWIN__)
#  define BOOST_CONTEXT_DECL __attribute__((__dllimport__))
# endif
#endif

#if ! defined(BOOST_CONTEXT_DECL)
# define BOOST_CONTEXT_DECL
#endif

#undef BOOST_CONTEXT_CALLDECL
#if (defined(i386) || defined(__i386__) || defined(__i386) \
     || defined(__i486__) || defined(__i586__) || defined(__i686__) \
     || defined(__X86__) || defined(_X86_) || defined(__THW_INTEL__) \
     || defined(__I86__) || defined(__INTEL__) || defined(__IA32__) \
     || defined(_M_IX86) || defined(_I86_)) && defined(_WIN32)
# define BOOST_CONTEXT_CALLDECL __cdecl
#else
# define BOOST_CONTEXT_CALLDECL
#endif

// stringizes X after its macro expansion
#define BOOST_CONTEXT_STRINGIZE_I( X) #X
#define BOOST_CONTEXT_STRINGIZE( X) BOOST_CONTEXT_STRINGIZE_I( X)

#if defined(BOOST_USE_SEGMENTED_STACKS)
# if ! ( (defined(__GNUC__) && (__GNUC__ > 4 || (__GNUC__ == 4 && __GNUC_MINOR__ >= 6) ) ) || \
         (defined(__clang__) && (__clang_major__ > 2 || ( __clang_major__ == 2 && __clang_minor__ > 3) ) ) )
#  error "compiler does not support segmented_stack stacks"
# endif
// Clang accepts -fsplit-stack for every architecture, but for ppc64 and s390x (whose
// libgcc has the split-stack functions) it emits no split-stack prologue (Clang 19, 23):
// the stack would not grow
# if defined(__clang__) && ! ( defined(__i386__) || defined(__x86_64__) )
#  error "Clang supports segmented_stack stacks only on x86"
# endif
// libgcc has no split-stack runtime on Windows
# if defined(_WIN32)
#  error "segmented stacks are not supported on Windows"
# endif
# define BOOST_CONTEXT_SEGMENTS 10
#endif

#if ! defined(BOOST_EXECUTION_CONTEXT)
# if defined(BOOST_USE_SEGMENTED_STACKS)
#  define BOOST_EXECUTION_CONTEXT 1
# else
#  define BOOST_EXECUTION_CONTEXT 2
# endif
#endif

// GCC and Clang with __builtin_fiber_switch() emit the context switch themselves
// (experimental/bits/fc_fcontext_builtin.hpp). The asm statement is used
// - if BOOST_CONTEXT_NO_FIBER_BUILTINS is defined
// - with BOOST_USE_TSX, because the compiler can put a vzeroupper in front of its switch
// - with BOOST_CONTEXT_TLS_STACK_PROTECTOR, because its switch does not exchange the guard
#if ! defined(BOOST_CONTEXT_NO_FIBER_BUILTINS) && ! defined(BOOST_USE_TSX) && \
    ! defined(BOOST_CONTEXT_TLS_STACK_PROTECTOR) && defined(__has_builtin) && \
    defined(__ELF__) && ( ( defined(__x86_64__) && ! defined(__ILP32__) ) || defined(__i386__) )
# if __has_builtin(__builtin_fiber_switch)
#  define BOOST_CONTEXT_FIBER_BUILTINS
# endif
#endif

// Code that uses the built-in functions and code that uses the asm statement can not
// exchange fibers: a suspended fiber looks different. Types and functions that depend on it
// have other symbols with the built-in functions, so that a program that mixes both does not
// link.
#if defined(BOOST_CONTEXT_FIBER_BUILTINS)
# define BOOST_CONTEXT_FIBER_ABI [[gnu::abi_tag( "fiber_builtins")]]
#else
# define BOOST_CONTEXT_FIBER_ABI
#endif

// modern architectures have cachelines with 64byte length
// ARM Cortex-A15 32/64byte, Cortex-A9 16/32/64bytes
// MIPS 74K: 32byte, 4KEc: 16byte
// it should be safe to use 64byte for all
static constexpr std::size_t cache_alignment{ 64 };
static constexpr std::size_t cacheline_length{ 64 };
// lookahead size for prefetching
static constexpr std::size_t prefetch_stride{ 4 * cacheline_length };

#if defined(__GLIBCPP__) || defined(__GLIBCXX__)
// GNU libstdc++ 3
#  define BOOST_CONTEXT_HAS_CXXABI_H
#elif defined(_LIBCPP_VERSION) && ! defined(_LIBCPP_ABI_MICROSOFT) && ! defined(_MSC_VER) && defined(__has_include)
// libc++ on libc++abi or libcxxrt
# if __has_include(<cxxabi.h>)
#  define BOOST_CONTEXT_HAS_CXXABI_H
# endif
#endif

#if defined( BOOST_CONTEXT_HAS_CXXABI_H )
# include <cxxabi.h>
#endif

// unwind(): the stack of a fiber is unwound with _Unwind_ForcedUnwind(), without an
// exception. That takes an unwinder that calls a stop function for every frame (libgcc, LLVM
// libunwind; SjLj exceptions have another entry point) and a C++ runtime whose personality
// routine enters handlers during a forced unwind:
// - libstdc++, which has a type for such handlers, abi::__forced_unwind;
// - libc++abi (its <cxxabi.h> defines _LIBCPPABI_VERSION), which enters only catch ( ...):
//   BOOST_CONTEXT_FORCED_UNWIND_CATCH_ALL. Not with the ARM EHABI: there its personality
//   routine registers a cleanup (__cxa_begin_cleanup()) before it enters a handler during a
//   forced unwind, and the next cleanup terminates the program.
// Only on ELF: libgcc calls its forced unwind for Windows SEH a hack, other formats are not
// tested.
#if defined(__ELF__) && ! defined(__USING_SJLJ_EXCEPTIONS__)
# if defined(__GLIBCXX__)
#  define BOOST_CONTEXT_FORCED_UNWIND
# elif defined(_LIBCPPABI_VERSION) && \
       ! ( defined(__arm__) && defined(__ARM_EABI__) && ! defined(__ARM_DWARF_EH__) )
#  define BOOST_CONTEXT_FORCED_UNWIND
#  define BOOST_CONTEXT_FORCED_UNWIND_CATCH_ALL
# endif
#endif

#if defined(__OpenBSD__)
// stacks need mmap(2) with MAP_STACK
# define BOOST_CONTEXT_USE_MAP_STACK
#endif

#endif // BOOST_CONTEXT_DETAIL_CONFIG_H
