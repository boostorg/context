
//          Copyright Oliver Kowalke 2026.
// Distributed under the Boost Software License, Version 1.0.
//    (See accompanying file LICENSE_1_0.txt or copy at
//          http://www.boost.org/LICENSE_1_0.txt)

// Check for unwind(): GCC or Clang on ELF without SjLj exceptions, with libstdc++ or with
// libc++ on libc++abi (there not with the ARM EHABI). Mirrors the condition of
// BOOST_CONTEXT_FORCED_UNWIND in experimental/bits/fib_config.hpp without including a Boost
// header, so that a compile error in the implementation itself makes the tests fail to build
// instead of silently disabling them.

#include <cstddef>

// <cxxabi.h> of libc++abi defines _LIBCPPABI_VERSION
#if defined(_LIBCPP_VERSION) && ! defined(_LIBCPP_ABI_MICROSOFT) && ! defined(_MSC_VER) && defined(__has_include)
# if __has_include(<cxxabi.h>)
#  include <cxxabi.h>
# endif
#endif

#if ! defined(__ELF__) || defined(__USING_SJLJ_EXCEPTIONS__)
# error "unwind() is not available"
#elif ! defined(__GLIBCXX__) && \
      ! ( defined(_LIBCPPABI_VERSION) && \
          ! ( defined(__arm__) && defined(__ARM_EABI__) && ! defined(__ARM_DWARF_EH__) ) )
# error "unwind() is not available"
#endif

int main() {}
