
//          Copyright Oliver Kowalke 2026.
// Distributed under the Boost Software License, Version 1.0.
//    (See accompanying file LICENSE_1_0.txt or copy at
//          http://www.boost.org/LICENSE_1_0.txt)

#ifndef BOOST_CONTEXT_DETAIL_FIBER_RECORD_H
#define BOOST_CONTEXT_DETAIL_FIBER_RECORD_H

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <new>
#include <span>
#include <stdexcept>
#include <type_traits>
#include <utility>

#include <experimental/bits/fc_config.hpp>
#include <experimental/bits/fc_fcontext.hpp>
#include <experimental/bits/fc_stack.hpp>
#include <experimental/bits/fc_state.hpp>

namespace std {
namespace experimental {
namespace detail {

// At the top of the stack of an explicit fiber: the state of the prepared fiber, stack_copy,
// entry_copy and deleter_copy. A fiber_context constructed without a stack has a
// fiber_default_stack as deleter_copy. `entry` is initialized before `deleter`.
template< typename F, typename D >
struct BOOST_CONTEXT_FIBER_ABI fiber_context_record : fiber_state {
    std::span< std::byte >      stack;
    [[no_unique_address]] F     entry;
    [[no_unique_address]] D     deleter;

    template< typename F2, typename D2 >
    fiber_context_record( std::span< std::byte > stack_, F2 && entry_, D2 && deleter_) :
        fiber_state{},
        stack( stack_),
        entry( std::forward< F2 >( entry_) ),
        deleter( std::forward< D2 >( deleter_) ) {
    }

    fiber_context_record( fiber_context_record const&) = delete;
    fiber_context_record & operator=( fiber_context_record const&) = delete;
};

// Runs on top of the successor of a fiber that terminated: destroys entry_copy, releases
// the stack with invoke( deleter_copy, stack_copy) and destroys deleter_copy. The successor
// receives an empty fiber_context.
template< typename Rec >
transfer_t fiber_context_exit( transfer_t t) noexcept {
    Rec * const rec = static_cast< Rec * >( static_cast< fiber_state * >( t.data) );
    auto deleter = std::move( rec->deleter);
    std::span< std::byte > const stack = rec->stack;
    std::destroy_at( rec);
    std::invoke( deleter, stack);
    return { nullptr, nullptr };
}

// first code of an explicit fiber; defined in <experimental/fiber_context>
template< typename Rec >
void fiber_context_entry( transfer_t t) noexcept;

// runs a fiber that is resumed for the first time, from its entry function to its end;
// defined in <experimental/fiber_context>
template< typename Rec >
void fiber_context_run( Rec * rec, fiber_state * previous);

// called by the fiber that resume_with( Fn && fn) resumes; defined in
// <experimental/fiber_context>
template< typename Fn >
BOOST_CONTEXT_FIBER_ABI transfer_t fiber_context_ontop( transfer_t t);

// Prepares a fiber on `stack`: constructs its record from `stack` and `args` at the top of
// the stack and returns the state of the prepared fiber. `segments` is the split-stack
// context the fiber starts in, nullptr for a stack that does not grow.
template< typename Rec, typename ... Args >
fiber_state * prepare_fiber_context( std::span< std::byte > stack, void ** segments, Args && ... args) {
    static_assert( alignof( Rec) <= 256, "fiber_context: over-aligned entry function or deleter");
    void * const storage = reinterpret_cast< void * >(
            ( reinterpret_cast< std::uintptr_t >( stack.data() + stack.size() ) - static_cast< std::uintptr_t >( sizeof( Rec) ) )
            & ~ static_cast< std::uintptr_t >( 0xff) );
    // 64 byte gap between the record and the stack of the fiber
    std::byte * const stack_top = static_cast< std::byte * >( storage) - 64;
    std::size_t const size = static_cast< std::size_t >( stack_top - stack.data() );
    // throws std::system_error if a fiber can not be prepared
    fcontext_t const fctx = make_fcontext( stack_top, size, & fiber_context_entry< Rec >);
    Rec * const rec = ::new ( storage) Rec( stack, std::forward< Args >( args) ... );
    // the fiber takes its record and switches back: it is prepared
    rec->suspended_at( fiber_context_start( fctx, rec, segments) );
    return rec;
}

// The stack a fiber needs in addition to its record and the alignment of the record. A
// constant, so that the length check is one compare, and none if the size is a constant
// expression.
inline constexpr std::size_t fiber_minimum_stack_size = 8 * 1024;

// The implementation-defined minimum length of the stack of a fiber with the record `Rec`:
// the record, its alignment, the gap below it and fiber_minimum_stack_size.
template< typename Rec >
inline constexpr std::size_t fiber_minimum_length = sizeof( Rec) + 0xff + 64 + fiber_minimum_stack_size;

// explicit fiber_context( F && entry): the fiber runs on a fiber_default_stack, which is
// released if the constructor throws. A default stack too short for the record is storage
// that can not be allocated: std::bad_alloc.
template< typename F >
fiber_state * create_fiber_context( F && entry) {
    using record = fiber_context_record< std::decay_t< F >, fiber_default_stack >;
    fiber_default_stack salloc;
    std::span< std::byte > const stack = salloc.allocate();
    try {
        if ( stack.size() < fiber_minimum_length< record >) {
            throw std::bad_alloc{};
        }
        return prepare_fiber_context< record >( stack, salloc.segments(), std::forward< F >( entry), salloc);
    } catch ( ...) {
        salloc( stack);
        throw;
    }
}

// fiber_context( F && entry, span< byte > stack, D && deleter): the fiber runs on `stack`,
// which does not grow. An exception leaves the stack to the caller: `deleter` is neither
// invoked nor moved from unless its own initialization throws.
template< typename F, typename D >
fiber_state * create_fiber_context( F && entry, std::span< std::byte > stack, D && deleter) {
    using record = fiber_context_record< std::decay_t< F >, std::decay_t< D > >;
    if ( stack.size() < fiber_minimum_length< record >) {
        throw std::length_error{ "fiber_context: stack is too small" };
    }
    return prepare_fiber_context< record >( stack, nullptr, std::forward< F >( entry), std::forward< D >( deleter) );
}

}}}

#endif // BOOST_CONTEXT_DETAIL_FIBER_RECORD_H
