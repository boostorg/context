
//          Copyright Oliver Kowalke 2026.
// Distributed under the Boost Software License, Version 1.0.
//    (See accompanying file LICENSE_1_0.txt or copy at
//          http://www.boost.org/LICENSE_1_0.txt)

// Check for unwind(): GCC or Clang with libstdc++ on ELF, without SjLj exceptions. Mirrors
// the condition of BOOST_CONTEXT_FORCED_UNWIND in experimental/bits/fib_config.hpp without
// including a Boost header, so that a compile error in the implementation itself makes the
// tests fail to build instead of silently disabling them.

#include <cstddef>

#if ! ( defined(__GLIBCXX__) && defined(__ELF__) && ! defined(__USING_SJLJ_EXCEPTIONS__) )
# error "unwind() is not available"
#endif

int main() {}
