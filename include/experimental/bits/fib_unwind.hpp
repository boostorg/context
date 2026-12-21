
//          Copyright Oliver Kowalke 2026.
// Distributed under the Boost Software License, Version 1.0.
//    (See accompanying file LICENSE_1_0.txt or copy at
//          http://www.boost.org/LICENSE_1_0.txt)

// unwind(): the stack of a fiber is unwound with _Unwind_ForcedUnwind(), without an
// exception

#ifndef BOOST_CONTEXT_DETAIL_FIBER_UNWIND_H
#define BOOST_CONTEXT_DETAIL_FIBER_UNWIND_H

#include <experimental/bits/fib_config.hpp>

#if defined(BOOST_CONTEXT_FORCED_UNWIND)

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <exception>

#include <unwind.h>

#include <experimental/bits/fib_exception_state.hpp>
#include <experimental/bits/fib_fcontext.hpp>
#include <experimental/bits/fib_state.hpp>

namespace std {
namespace experimental {
namespace detail {

// One call of unwind(), in the frame of fiber_unwind(): the fiber that unwinds another one
// waits there until the stack of that fiber is unwound, so the exception object is not on
// the stack that is unwound.
struct fiber_unwinder {
    // The state of the waiting fiber. First member: the fiber that is unwound receives its
    // address as the state of the previous fiber.
    fiber_state         self;
    // Zeros in front of the exception object. libstdc++ and libc++abi take an exception that
    // a handler caught for the last member of the header of a C++ exception
    // (__cxa_exception) and keep the address at which that header would begin: at most 12
    // pointers in front of `exception`. fiber_unwind_caught() finds the exception object
    // behind the zeros, and a terminate handler that asks for the type of the caught
    // exception gets none.
    static constexpr std::size_t    header_words = 16;
    alignas( _Unwind_Exception) std::uintptr_t  header[ header_words];
    // the exception object of the forced unwind; not a C++ exception
    _Unwind_Exception   exception;
    // the address of this object: an exception object of other origin is not followed by
    // the address it would have as a member of a fiber_unwinder
    fiber_unwinder *    identity;
};

static_assert( offsetof( fiber_unwinder, exception) ==
               offsetof( fiber_unwinder, header) + sizeof( fiber_unwinder::header),
               "fiber_unwinder: padding between header and exception");

// The stop function of the forced unwind: the unwinder calls it for every frame before the
// cleanups or the handler of that frame run. It must not have a split-stack prologue: while
// the unwinder passes from a stack segment to the previous one, the stack pointer is still
// in the newer segment, but libgcc already compares it with the limit of the older one, and
// __morestack() would hand out the stack that the unwinder runs on. GCC accepts the
// attribute only on a declaration that precedes the definition.
[[gnu::no_split_stack]] inline
_Unwind_Reason_Code fiber_unwind_stop( int, _Unwind_Action, _Unwind_Exception_Class, _Unwind_Exception *,
                                       _Unwind_Context *, void *) noexcept;

inline
_Unwind_Reason_Code fiber_unwind_stop( int, _Unwind_Action actions, _Unwind_Exception_Class, _Unwind_Exception *,
                                       _Unwind_Context *, void *) noexcept {
    if ( 0 != ( actions & _UA_END_OF_STACK) ) [[unlikely]] {
        // No entry function ended the unwinding: not an explicit fiber, or a function
        // without unwind information.
        std::terminate();
    }
    return _URC_NO_REASON;
}

// The exception_cleanup of the forced unwind. __cxa_end_catch() calls it when a handler that
// caught the unwinding (catch ( ...) ) ends without rethrowing it, which would let the fiber
// go on. It starts the forced unwind again: the unwinding continues with the function that
// contains the handler. Not noexcept: the unwinding passes this frame.
//
// The function does not return to __cxa_end_catch(). libc++abi takes the exception from its
// list of caught exceptions only after the call (libstdc++ before it), so this is done
// here: the next handler that catches the unwinding has to find the list empty, because a
// C++ runtime handles only one exception at a time that is not a C++ exception, and
// terminates the program otherwise.
inline void fiber_unwind_cleanup( _Unwind_Reason_Code, _Unwind_Exception * exception) {
    manage_exception_state::end_catch();
    _Unwind_ForcedUnwind( exception, & fiber_unwind_stop, nullptr);
    // returns only if the stack can not be unwound
    std::terminate();
}

// Runs on top of the fiber that unwind() unwinds, like a function passed to resume_with():
// unwinds the stack of the fiber up to the handler of fiber_context_entry(), which ends
// the fiber. Does not return.
inline transfer_t fiber_context_unwind( transfer_t t) {
    fiber_unwinder * const u = reinterpret_cast< fiber_unwinder * >( static_cast< fiber_state * >( t.data) );
    _Unwind_ForcedUnwind( & u->exception, & fiber_unwind_stop, nullptr);
    // returns only if the stack can not be unwound
    std::terminate();
}

// The unwinder whose exception the handler that is executed caught; nullptr if unwind() did
// not start the unwinding (thread cancellation). `caught` is the address that the C++
// runtime keeps for the handler (see fiber_unwinder::header): from there on zeros, then the
// exception object, then the address of its unwinder. Nothing is kept per thread or per
// module for this: the fiber may be unwound by code of another shared library, and its
// frames may be in any stack segment. Reads header_words + 1 words at most and one word
// behind an exception object.
inline fiber_unwinder * fiber_unwind_caught( void const * caught) noexcept {
    char const * p = static_cast< char const * >( caught);
    std::uintptr_t word;
    for ( std::size_t zeros = 0; ; ++zeros, p += sizeof( word) ) {
        std::memcpy( & word, p, sizeof( word) );
        if ( 0 != word) {
            break;
        }
        if ( fiber_unwinder::header_words == zeros) {
            return nullptr;
        }
    }
    // if unwind() started the unwinding, `p` is its exception object, which begins with its
    // class
    char const * const u = p - offsetof( fiber_unwinder, exception);
    std::memcpy( & word, u + offsetof( fiber_unwinder, identity), sizeof( word) );
    if ( reinterpret_cast< std::uintptr_t >( u) != word) {
        return nullptr;
    }
    return reinterpret_cast< fiber_unwinder * >( const_cast< char * >( u) );
}

// Called by the handler of fiber_context_entry() with the forced unwind it caught: ends the
// fiber whose record is at `record`. If unwind() started the unwinding, the fiber that
// called it is the successor: `exit` destroys entry_copy and releases the stack on top of
// it. This fiber is not resumed again and switches without its split-stack context. The
// exception state it leaves behind, the forced unwind as caught exception and, with
// libstdc++, one uncaught exception for every handler that rethrew it, is discarded.
//
// Otherwise std::terminate() is called. The exception state is emptied first as well: the
// terminate handler of libstdc++ takes what the handler caught for a C++ exception.
//
// With libc++abi the handler catches everything (BOOST_CONTEXT_FORCED_UNWIND_CATCH_ALL), also
// a C++ exception that leaves the entry function. The program terminates for it as without
// the handler, and the exception stays the handled one, so that a terminate handler can
// report it.
//
// Not inlined: one copy for all instantiations of fiber_context_entry(). Does not return,
// but is not declared [[noreturn]]: with the attribute Clang keeps a store in the path of
// fiber_context_entry() on which a fiber ends normally.
[[gnu::noinline]] inline
void fiber_unwind_finish( fiber_state * record, transfer_t (* exit)( transfer_t) ) noexcept {
#if defined(BOOST_CONTEXT_FORCED_UNWIND_CATCH_ALL)
    // only a C++ exception is one that std::current_exception() returns
    if ( std::current_exception() ) [[unlikely]] {
        std::terminate();
    }
#endif
    fiber_unwinder * const u = fiber_unwind_caught( manage_exception_state::caught() );
    manage_exception_state::discard();
    if ( nullptr == u) [[unlikely]] {
        std::terminate();
    }
    ontop_fcontext( u->self.fctx, record, exit);
}

// unwind(): suspends the running fiber and resumes the fiber with the state `state`, which
// unwinds its stack and ends; fiber_context_exit() then destroys entry_copy and releases
// the stack on top of the running fiber. Not inlined: an unwinding is rare, and its switch
// does not have to be in the frame of the caller.
[[gnu::noinline]] inline void fiber_unwind( fiber_state * const state) {
    manage_exception_state exstate;
    fiber_unwinder u{};
    u.self.owner = exstate.thread();
    // Not the class of a C++ exception. Its first and its last byte are even: libstdc++
    // takes a class with an odd low byte for a dependent C++ exception before it tests
    // anything else (__cxa_current_exception_type(), which its terminate handler calls).
    static constexpr char exception_class[ 8] = { 'B', 'C', 'T', 'X', 'U', 'N', 'W', 'D' };
    static_assert( 0 == ( exception_class[ 0] & 1) && 0 == ( exception_class[ 7] & 1),
                   "fiber_unwind: exception class of a dependent C++ exception");
    std::memcpy( & u.exception.exception_class, exception_class, sizeof( exception_class) );
    u.exception.exception_cleanup = & fiber_unwind_cleanup;
    u.identity = & u;
    fiber_context_switch( state->fctx, & u.self, & fiber_context_unwind);
}

}}}

#endif // BOOST_CONTEXT_FORCED_UNWIND

#endif // BOOST_CONTEXT_DETAIL_FIBER_UNWIND_H
