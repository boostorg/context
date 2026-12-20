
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

#include <experimental/bits/fib_config.hpp>
#include <experimental/bits/fib_fcontext.hpp>
#include <experimental/bits/fib_fixedsize_stack.hpp>
#include <experimental/bits/fib_segmented_stack.hpp>
#include <experimental/bits/fib_stack_context.hpp>
#include <experimental/bits/fib_stack_traits.hpp>
#include <experimental/bits/fib_state.hpp>

namespace std {
namespace experimental {
namespace detail {

// stack_copy and deleter_copy of a fiber_context constructed with a stack
template< typename D >
struct fiber_stack_deleter {
    std::span< std::byte >      stack;
    [[no_unique_address]] D     deleter;

    template< typename D2 >
    fiber_stack_deleter( std::span< std::byte > stack_, D2 && deleter_) :
        stack( stack_),
        deleter( std::forward< D2 >( deleter_) ) {
    }

    // invoke( deleter_copy, stack_copy)
    void deallocate( stack_context &) noexcept {
        std::invoke( deleter, stack);
    }
};

// At the top of the stack of an explicit fiber: the state of the prepared fiber,
// entry_copy and what releases the stack. `entry` is initialized before `salloc`.
template< typename F, typename StackAlloc >
struct fiber_context_record : fiber_state {
    stack_context                       sctx;
    [[no_unique_address]] F             entry;
    [[no_unique_address]] StackAlloc    salloc;

    template< typename F2, typename ... SA >
    fiber_context_record( stack_context const& sctx_, F2 && entry_, SA && ... salloc_) :
        fiber_state{ nullptr, nullptr },
        sctx( sctx_),
        entry( std::forward< F2 >( entry_) ),
        salloc( std::forward< SA >( salloc_) ... ) {
    }

    fiber_context_record( fiber_context_record const&) = delete;
    fiber_context_record & operator=( fiber_context_record const&) = delete;
};

// Runs on top of the successor of a fiber that terminated: destroys entry_copy, releases
// the stack and destroys what released it. The successor receives an empty fiber_context.
template< typename Rec >
transfer_t fiber_context_exit( transfer_t t) noexcept {
    Rec * const rec = static_cast< Rec * >( static_cast< fiber_state * >( t.data) );
    auto salloc = std::move( rec->salloc);
    stack_context sctx = rec->sctx;
    std::destroy_at( rec);
    salloc.deallocate( sctx);
    return { nullptr, nullptr };
}

// first code of an explicit fiber; defined in <experimental/fiber_context>
template< typename Rec >
void fiber_context_entry( transfer_t t) noexcept;

// called by the fiber that resume_with( Fn && fn) resumes; defined in
// <experimental/fiber_context>
template< typename Fn >
transfer_t fiber_context_ontop( transfer_t t);

// Prepares a fiber on the stack `sctx`: constructs its record from `args` at the top of the
// stack and returns the state of the prepared fiber.
template< typename Rec, typename ... Args >
fiber_state * prepare_fiber_context( stack_context & sctx, Args && ... args) {
    static_assert( alignof( Rec) <= 256, "fiber_context: over-aligned entry function or deleter");
    void * const storage = reinterpret_cast< void * >(
            ( reinterpret_cast< std::uintptr_t >( sctx.sp) - static_cast< std::uintptr_t >( sizeof( Rec) ) )
            & ~ static_cast< std::uintptr_t >( 0xff) );
    // 64 byte gap between the record and the stack of the fiber
    void * const stack_top = static_cast< std::byte * >( storage) - 64;
    void * const stack_bottom = static_cast< std::byte * >( sctx.sp) - sctx.size;
    std::size_t const size = static_cast< std::size_t >(
            static_cast< std::byte * >( stack_top) - static_cast< std::byte * >( stack_bottom) );
    // throws std::system_error if a fiber can not be prepared
    fcontext_t const fctx = make_fcontext( stack_top, size, & fiber_context_entry< Rec >);
    Rec * const rec = ::new ( storage) Rec( sctx, std::forward< Args >( args) ... );
    // the fiber takes its record and switches back: it is prepared
    rec->fctx = fiber_context_start( fctx, rec, sctx);
    return rec;
}

// The stack a fiber needs in addition to its record and the alignment of the record. A
// constant, so that the length check is one compare, and none if the size is a constant
// expression: stack_traits::minimum_size() calls sysconf() on every call with glibc 2.34 or
// later.
inline constexpr std::size_t fiber_minimum_stack_size = 8 * 1024;

// The implementation-defined minimum length of the stack of a fiber with the record `Rec`:
// the record, its alignment, the gap below it and fiber_minimum_stack_size.
template< typename Rec >
inline constexpr std::size_t fiber_minimum_length = sizeof( Rec) + 0xff + 64 + fiber_minimum_stack_size;

// explicit fiber_context( F && entry): the stack is a default_stack. A default stack too
// short for the record is storage that can not be allocated: std::bad_alloc.
template< typename F >
fiber_state * create_fiber_context( F && entry) {
    using record = fiber_context_record< std::decay_t< F >, default_stack >;
    default_stack salloc;
    stack_context sctx = salloc.allocate();
    try {
        if ( sctx.size < fiber_minimum_length< record >) {
            throw std::bad_alloc{};
        }
        return prepare_fiber_context< record >( sctx, std::forward< F >( entry), salloc);
    } catch ( ...) {
        salloc.deallocate( sctx);
        throw;
    }
}

// fiber_context( F && entry, span< byte > stack, D && deleter). An exception leaves the
// stack to the caller: `deleter` is neither invoked nor moved from unless its own
// initialization throws.
template< typename F, typename D >
fiber_state * create_fiber_context( F && entry, std::span< std::byte > stack, D && deleter) {
    using record = fiber_context_record< std::decay_t< F >, fiber_stack_deleter< std::decay_t< D > > >;
    if ( stack.size() < fiber_minimum_length< record >) {
        throw std::length_error{ "fiber_context: stack is too small" };
    }
    stack_context sctx;
    sctx.size = stack.size();
    sctx.sp = stack.data() + stack.size();
    return prepare_fiber_context< record >( sctx, std::forward< F >( entry), stack, std::forward< D >( deleter) );
}

}}}

#endif // BOOST_CONTEXT_DETAIL_FIBER_RECORD_H
