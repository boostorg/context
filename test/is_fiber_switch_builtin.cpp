
//          Copyright Oliver Kowalke 2026.
// Distributed under the Boost Software License, Version 1.0.
//    (See accompanying file LICENSE_1_0.txt or copy at
//          http://www.boost.org/LICENSE_1_0.txt)

// Does the library use built-in functions of the compiler for the context switch? Then the
// tests are also built with the inline assembly.

#include <experimental/bits/fc_config.hpp>

#if ! defined(BOOST_CONTEXT_FIBER_BUILTINS)
# error "no built-in functions for the context switch"
#endif

int main() {}
