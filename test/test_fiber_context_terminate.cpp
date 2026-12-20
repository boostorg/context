
//          Copyright Oliver Kowalke 2026.
// Distributed under the Boost Software License, Version 1.0.
//    (See accompanying file LICENSE_1_0.txt or copy at
//          http://www.boost.org/LICENSE_1_0.txt)

// std::experimental::fiber_context calls std::terminate ([except.terminate]) when a
// non-empty fiber_context is destroyed or assigned to and when an entry function returns
// an empty fiber_context or exits via an exception. The case is the argument of the
// program; the terminate handler ends it with exit status 0, a case that returns fails.

#include <cstdlib>
#include <exception>
#include <stdexcept>
#include <string>
#include <utility>

#include <experimental/fiber_context>

namespace ctx = std::experimental;

namespace {

ctx::fiber_context entry( ctx::fiber_context && caller) {
    return std::move( caller);
}

[[noreturn]] void terminated() {
    std::_Exit( 0);
}

void run( std::string const& kind) {
    if ( "destroy" == kind) {
        // D1: a prepared fiber_context goes out of scope
        ctx::fiber_context f{ entry };
    } else if ( "assign" == kind) {
        // D2: a fiber_context is assigned to a prepared fiber_context
        ctx::fiber_context f{ entry };
        ctx::fiber_context g{ entry };
        f = std::move( g);
    } else if ( "self" == kind) {
        // D3: a non-empty fiber_context is assigned to itself
        ctx::fiber_context f{ entry };
        ctx::fiber_context & r = f;
        f = std::move( r);
    } else if ( "empty" == kind) {
        // D4: the entry function returns an empty fiber_context
        ctx::fiber_context f{ []( ctx::fiber_context && caller) {
            static ctx::fiber_context keep;
            keep = std::move( caller);
            return ctx::fiber_context{};
        }};
        f = std::move( f).resume();
    } else if ( "throw" == kind) {
        // D5: the entry function exits via an exception
        ctx::fiber_context f{ []( ctx::fiber_context && caller) -> ctx::fiber_context {
            static ctx::fiber_context keep;
            keep = std::move( caller);
            throw std::runtime_error{ "escapes the entry function" };
        }};
        f = std::move( f).resume();
    }
}

}

int main( int argc, char * argv[]) {
    if ( 2 != argc) {
        return 2;
    }
    std::set_terminate( terminated);
    run( argv[ 1]);
    return 1;
}
