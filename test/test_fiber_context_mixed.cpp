
//          Copyright Oliver Kowalke 2026.
// Distributed under the Boost Software License, Version 1.0.
//    (See accompanying file LICENSE_1_0.txt or copy at
//          http://www.boost.org/LICENSE_1_0.txt)

// Code that switches with the built-in functions of the compiler and code that switches with
// the inline assembly can not exchange fibers. Boost.Build compiles this file twice, once
// with BOOST_CONTEXT_NO_FIBER_BUILTINS, and expects that the two objects do not link.

#include <utility>

#include <experimental/fiber_context>

using std::experimental::fiber_context;

fiber_context resume( fiber_context && f);

#if defined(BOOST_CONTEXT_NO_FIBER_BUILTINS)

fiber_context resume( fiber_context && f) {
    return std::move( f).resume();
}

#else

int main() {
    fiber_context f{ []( fiber_context && caller) { return std::move( caller); } };
    f = resume( std::move( f) );
}

#endif
