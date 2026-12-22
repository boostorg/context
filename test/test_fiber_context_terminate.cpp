
//          Copyright Oliver Kowalke 2026.
// Distributed under the Boost Software License, Version 1.0.
//    (See accompanying file LICENSE_1_0.txt or copy at
//          http://www.boost.org/LICENSE_1_0.txt)

// std::experimental::fiber_context calls std::terminate ([except.terminate]) when a
// non-empty fiber_context is destroyed or assigned to and when an entry function returns
// an empty fiber_context or exits via an exception. So does the unwinding of a fiber with
// unwind() where it can neither go on nor let the fiber go on. The case is the argument of
// the program; the terminate handler ends it with exit status 0, a case that returns fails,
// and so does one that goes on where it must not or terminates in the wrong state (exit
// status 5 to 9).

#include <cstdlib>
#include <exception>
#include <stdexcept>
#include <string>
#include <utility>

#include <experimental/fiber_context>

#if defined(BOOST_CONTEXT_FORCED_UNWIND)
# include <cxxabi.h>
# include <unwind.h>
#endif

namespace ctx = std::experimental;

namespace {

ctx::fiber_context entry( ctx::fiber_context && caller) {
    return std::move( caller);
}

#if defined(BOOST_CONTEXT_FORCED_UNWIND)
// set by a case that terminates while the unwinding of unwind() is what a handler caught
bool unwinding_caught = false;
// set by a case that terminates because a C++ exception leaves an entry function
bool exception_escaped = false;
#endif

[[noreturn]] void terminated() {
#if defined(BOOST_CONTEXT_FORCED_UNWIND)
    // the terminate handler of libstdc++ asks for the type of the caught exception and uses
    // it: the unwinding has none
    if ( unwinding_caught && nullptr != abi::__cxa_current_exception_type() ) {
        std::_Exit( 8);
    }
    // a C++ exception that left an entry function is still the handled exception, so that a
    // terminate handler can report it: with libc++abi the handler that ends a fiber unwound
    // by unwind() catches such an exception too
    if ( exception_escaped && ! std::current_exception() ) {
        std::_Exit( 9);
    }
#endif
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
#if defined(BOOST_CONTEXT_FORCED_UNWIND)
        exception_escaped = true;
#endif
        ctx::fiber_context f{ []( ctx::fiber_context && caller) -> ctx::fiber_context {
            static ctx::fiber_context keep;
            keep = std::move( caller);
            throw std::runtime_error{ "escapes the entry function" };
        }};
        f = std::move( f).resume();
    }
}

#if defined(BOOST_CONTEXT_FORCED_UNWIND)
// suspends the fiber whose entry function was called with `caller`
[[gnu::noinline]] void suspend( ctx::fiber_context & caller) {
    caller = std::move( caller).resume();
}

// a handler in a function that is noexcept ends without rethrowing
[[gnu::noinline]] void swallow_noexcept( ctx::fiber_context & caller) noexcept {
    try {
        suspend( caller);
    } catch ( ...) {
    }
}

// a handler ends with another exception
[[gnu::noinline]] void convert( ctx::fiber_context & caller) {
    try {
        suspend( caller);
    } catch ( ...) {
        throw std::runtime_error{ "instead of the unwinding" };
    }
}

// a forced unwind that unwind() did not start, like thread cancellation
_Unwind_Reason_Code foreign_stop( int, _Unwind_Action actions, _Unwind_Exception_Class, _Unwind_Exception *,
                                  _Unwind_Context *, void *) {
    if ( 0 != ( actions & _UA_END_OF_STACK) ) {
        std::_Exit( 3);
    }
    return _URC_NO_REASON;
}

[[noreturn]] void foreign_unwind() {
    // zeros around the exception object, as in front of the exception object of unwind():
    // only what unwind() keeps behind its exception object tells the two apart
    static struct {
        void *              front[ 32];
        _Unwind_Exception   exception;
        void *              behind[ 32];
    } foreign{};
    _Unwind_ForcedUnwind( & foreign.exception, & foreign_stop, nullptr);
    std::_Exit( 4);
}

void run_unwind( std::string const& kind) {
    if ( "unwind_noexcept" == kind) {
        // U1: a handler in a function that is noexcept catches the unwinding and ends
        // without rethrowing it; the program terminates with the unwinding as the caught
        // exception, which has no type
        unwinding_caught = true;
        ctx::fiber_context f{ []( ctx::fiber_context && caller) -> ctx::fiber_context {
            swallow_noexcept( caller);
            std::_Exit( 5);
        }};
        f = std::move( f).resume();
        ctx::unwind( std::move( f) );
        std::_Exit( 7);
    } else if ( "unwind_throw" == kind) {
        // U2: a handler catches the unwinding and ends with another exception
        ctx::fiber_context f{ []( ctx::fiber_context && caller) -> ctx::fiber_context {
            try {
                convert( caller);
            } catch ( std::runtime_error const&) {
                std::_Exit( 5);
            }
            std::_Exit( 6);
        }};
        f = std::move( f).resume();
        ctx::unwind( std::move( f) );
        std::_Exit( 7);
    } else if ( "unwind_stacked" == kind) {
        // U3: the fiber waits in a handler, and a catch ( ...) below it catches the unwinding
        ctx::fiber_context f{ []( ctx::fiber_context && caller) -> ctx::fiber_context {
            try {
                throw 1;
            } catch ( int) {
                try {
                    suspend( caller);
                } catch ( ...) {
                    std::_Exit( 5);
                }
            }
            std::_Exit( 6);
        }};
        f = std::move( f).resume();
        ctx::unwind( std::move( f) );
        std::_Exit( 7);
    } else if ( "unwind_implicit" == kind) {
        // U4: the fiber of main() has no entry function that ends the unwinding
        ctx::fiber_context f{ []( ctx::fiber_context && caller) -> ctx::fiber_context {
            ctx::unwind( std::move( caller) );
            std::_Exit( 5);
        }};
        f = std::move( f).resume();
        std::_Exit( 7);
    } else if ( "unwind_foreign" == kind) {
        // U5: a forced unwind that unwind() did not start reaches the entry function
        ctx::fiber_context f{ []( ctx::fiber_context && caller) -> ctx::fiber_context {
            static ctx::fiber_context keep;
            keep = std::move( caller);
            foreign_unwind();
        }};
        f = std::move( f).resume();
        std::_Exit( 7);
    } else if ( "unwind_again" == kind) {
        // U6: a handler that caught the unwinding resumes another fiber, which calls
        // unwind() for the fiber that waits in the handler
        unwinding_caught = true;
        static ctx::fiber_context other{ []( ctx::fiber_context && c) -> ctx::fiber_context {
            ctx::unwind( std::move( c) );
            std::_Exit( 5);
        }};
        ctx::fiber_context f{ []( ctx::fiber_context && caller) -> ctx::fiber_context {
            try {
                suspend( caller);
            } catch ( ...) {
                other = std::move( other).resume();
            }
            std::_Exit( 6);
        }};
        f = std::move( f).resume();
        ctx::unwind( std::move( f) );
        std::_Exit( 7);
    } else if ( "unwind_nonempty" == kind) {
        // U7: a handler that caught the unwinding resumes another fiber and is resumed by
        // it; the fiber_context of that fiber is on the stack that is unwound
        ctx::fiber_context f{ []( ctx::fiber_context && caller) -> ctx::fiber_context {
            try {
                suspend( caller);
            } catch ( ...) {
                ctx::fiber_context other{ []( ctx::fiber_context && c) {
                    return std::move( c).resume();
                }};
                other = std::move( other).resume();
                if ( other.empty() ) {
                    std::_Exit( 5);
                }
            }
            std::_Exit( 6);
        }};
        f = std::move( f).resume();
        ctx::unwind( std::move( f) );
        std::_Exit( 7);
    }
}
#endif

}

int main( int argc, char * argv[]) {
    if ( 2 != argc) {
        return 2;
    }
    std::set_terminate( terminated);
    run( argv[ 1]);
#if defined(BOOST_CONTEXT_FORCED_UNWIND)
    run_unwind( argv[ 1]);
#endif
    return 1;
}
