
//          Copyright Oliver Kowalke 2026.
// Distributed under the Boost Software License, Version 1.0.
//    (See accompanying file LICENSE_1_0.txt or copy at
//          http://www.boost.org/LICENSE_1_0.txt)

#ifndef BOOST_CONTEXT_DETAIL_FIBER_STATE_H
#define BOOST_CONTEXT_DETAIL_FIBER_STATE_H

#include <concepts>
#include <type_traits>

#include <experimental/bits/fc_config.hpp>
#include <experimental/bits/fc_fcontext.hpp>
#include <experimental/bits/fc_stack.hpp>

namespace std {
namespace experimental {

class BOOST_CONTEXT_FIBER_ABI fiber_context;

namespace detail {

// What a fiber_context holds: one object for every prepared or suspended fiber. For a
// prepared fiber it is the head of the record at the top of the stack of the fiber, for a
// suspended fiber it is in the frame of the resume() or resume_with() call the fiber is
// suspended in.
#if defined(BOOST_CONTEXT_FIBER_BUILTINS)
struct BOOST_CONTEXT_FIBER_ABI fiber_state {
    // The context-data is part of the state, so its address is known before the switch:
    // neither the fiber that is resumed nor the next switch has to load it. First member:
    // the fiber that is resumed gets this address as that of the state.
    context_data    context;
    // identifies the owning thread (manage_exception_state::thread(), which the next switch
    // to this fiber uses again); nullptr: prepared, no owning thread
    void const *    owner;

    fcontext_t fctx() noexcept {
        return & context;
    }

    void suspended_at( fcontext_t) noexcept {
    }
};
#else
struct fiber_state {
    // where the fiber is resumed; for a suspended fiber the fiber that is resumed writes it
    fcontext_t      position;
    // identifies the owning thread (manage_exception_state::thread(), which the next switch
    // to this fiber uses again); nullptr: prepared, no owning thread
    void const *    owner;

    fcontext_t fctx() const noexcept {
        return position;
    }

    void suspended_at( fcontext_t fctx) noexcept {
        position = fctx;
    }
};
#endif

// the state of a fiber suspended in resume_with( Fn && fn): the fiber that is resumed
// invokes `fn`
template< typename Fn >
struct BOOST_CONTEXT_FIBER_ABI fiber_resume_state : fiber_state {
    std::remove_reference_t< Fn > *     fn;
};

// Mandates of an entry function and of a function passed to resume_with():
// is_invocable_v< F, fiber_context && > is true and
// invoke_result_t< F, fiber_context && > && denotes fiber_context &&
template< typename F >
concept fiber_function =
    std::is_invocable_v< F, fiber_context && > &&
    std::same_as< std::invoke_result_t< F, fiber_context && > &&, fiber_context && >;

// The fiber context switch. Suspends the running fiber, which `from` represents until it is
// resumed, resumes the fiber suspended at `to` and has it call `fn`. Returns, when the
// suspended fiber is resumed, the state of the previous fiber: nullptr if the previous fiber
// terminated or the function it passed to resume_with() returned an empty fiber_context.
//
// A fiber context switch also switches the split-stack context of libgcc: the stack
// segments and the guard that the prologue of a function compiled with -fsplit-stack
// compares the stack pointer with. A fiber keeps its split-stack context on its stack while
// it is suspended and installs it again when it is resumed, before `fn` runs on top of it.
[[gnu::always_inline]] inline
fiber_state * fiber_context_switch( fcontext_t const to, fiber_state * const from, transfer_t (* fn)( transfer_t) ) {
#if defined(BOOST_USE_SEGMENTED_STACKS)
    void * ss[ BOOST_CONTEXT_SEGMENTS];
    __splitstack_getcontext( ss);
#endif
#if defined(BOOST_CONTEXT_FIBER_BUILTINS)
    context_data * const fctx = inline_switch( from->context, to, from, fn);
#else
    void * vp = from;
    void * const fctx = inline_switch( to, vp, fn);
#endif
#if defined(BOOST_USE_SEGMENTED_STACKS)
    __splitstack_setcontext( ss);
#endif
#if defined(BOOST_CONTEXT_FIBER_BUILTINS)
    if ( nullptr != fctx->fn) [[unlikely]] {
        return static_cast< fiber_state * >( fctx->fn( transfer_t{ fctx, fctx->vp }).data);
    }
    // the previous fiber was suspended by this function, too
    return reinterpret_cast< fiber_state * >( fctx);
#else
    fiber_state * previous = static_cast< fiber_state * >( vp);
    if ( nullptr != previous) [[likely]] {
        previous->suspended_at( fctx);
    }
    if ( nullptr != fn) [[unlikely]] {
        previous = static_cast< fiber_state * >( fn( transfer_t{ fctx, previous }).data);
    }
    return previous;
#endif
}

// Enters a new context, which takes its record in fiber_context_entry() and switches back.
// fiber_context_entry() has to run in the split-stack context of the new stack: `segments`,
// or none (nullptr) for a stack that does not grow.
[[gnu::always_inline]] inline
fcontext_t fiber_context_start( fcontext_t const fctx, fiber_state * const record, [[maybe_unused]] void ** const segments) {
#if defined(BOOST_USE_SEGMENTED_STACKS)
    void * ss[ BOOST_CONTEXT_SEGMENTS];
    __splitstack_getcontext( ss);
    void * none[ BOOST_CONTEXT_SEGMENTS] = {};
    __splitstack_setcontext( nullptr != segments ? segments : none);
#endif
    fcontext_t const started = jump_fcontext( fctx, record).fctx;
#if defined(BOOST_USE_SEGMENTED_STACKS)
    __splitstack_setcontext( ss);
#endif
    return started;
}

}}}

#endif // BOOST_CONTEXT_DETAIL_FIBER_STATE_H
