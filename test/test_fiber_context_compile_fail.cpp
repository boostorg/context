
//          Copyright Oliver Kowalke 2026.
// Distributed under the Boost Software License, Version 1.0.
//    (See accompanying file LICENSE_1_0.txt or copy at
//          http://www.boost.org/LICENSE_1_0.txt)

// Ill-formed uses of std::experimental::fiber_context. Without BOOST_CONTEXT_TEST_CASE the
// file compiles; BOOST_CONTEXT_TEST_CASE=1 to 10 select a use that must not compile.

#include <cstddef>
#include <functional>
#include <span>
#include <utility>

#include <experimental/fiber_context>

namespace ctx = std::experimental;

ctx::fiber_context entry( ctx::fiber_context && caller) {
    return std::move( caller);
}

int main() {
    ctx::fiber_context f{ entry };
    ctx::fiber_context g;
#if ! defined(BOOST_CONTEXT_TEST_CASE)
    g = std::move( f).resume_with( entry);
    f = std::move( g).resume_with( std::identity{});
#elif BOOST_CONTEXT_TEST_CASE == 1
    // the constructor is explicit
    ctx::fiber_context h = entry;
#elif BOOST_CONTEXT_TEST_CASE == 2
    // resume() is rvalue-qualified
    g = f.resume();
#elif BOOST_CONTEXT_TEST_CASE == 3
    // resume_with() is rvalue-qualified
    g = f.resume_with( entry);
#elif BOOST_CONTEXT_TEST_CASE == 4
    // not copy constructible
    ctx::fiber_context h{ f };
#elif BOOST_CONTEXT_TEST_CASE == 5
    // not copy assignable
    g = f;
#elif BOOST_CONTEXT_TEST_CASE == 6
    // the entry function does not return fiber_context
    ctx::fiber_context h{ []( ctx::fiber_context &&) {} };
#elif BOOST_CONTEXT_TEST_CASE == 7
    // the function passed to resume_with() is not invocable with fiber_context &&
    g = std::move( f).resume_with( []( ctx::fiber_context & caller) {
        return std::move( caller);
    });
#elif BOOST_CONTEXT_TEST_CASE == 8
    // the deleter is not invocable with span< byte >
    ctx::fiber_context h{ entry, std::span< std::byte >{}, []( int) {} };
#elif BOOST_CONTEXT_TEST_CASE == 9
    // no comparison operators
    [[maybe_unused]] bool b = f == g;
#elif BOOST_CONTEXT_TEST_CASE == 10
    // operator bool is explicit
    [[maybe_unused]] bool b = f;
#endif
    return 0;
}
