
//          Copyright Oliver Kowalke 2017.
// Distributed under the Boost Software License, Version 1.0.
//    (See accompanying file LICENSE_1_0.txt or copy at
//          http://www.boost.org/LICENSE_1_0.txt)

#ifndef BOOST_CONTEXT_FIBER_H
#define BOOST_CONTEXT_FIBER_H

#include <experimental/bits/fib_config.hpp>

#include <cassert>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <ostream>
#include <utility>

#include <experimental/bits/fib_disable_overload.hpp>
#include <experimental/bits/fib_exception.hpp>
#include <experimental/bits/fib_exception_state.hpp>
#include <experimental/bits/fib_fcontext.hpp>
#include <experimental/bits/fib_fixedsize_stack.hpp>
#include <experimental/bits/fib_preallocated.hpp>
#include <experimental/bits/fib_segmented_stack.hpp>
#include <experimental/bits/fib_stack_context.hpp>

namespace std {
namespace experimental {
namespace detail {

#if defined(BOOST_USE_SEGMENTED_STACKS)
// A fiber switch also switches the split-stack context of libgcc: the stack segments
// and the guard that the prologue of a function compiled with -fsplit-stack compares
// the stack pointer with. A context keeps its split-stack context on its stack while
// it is suspended and installs it again when it is resumed, before the function
// passed with the switch runs on top of it. A context that is not resumed again (the
// end of fiber_entry()) can switch without it.
[[gnu::always_inline]] inline
transfer_t fiber_switch( fcontext_t const to, void * vp, transfer_t (* fn)( transfer_t) ) {
    void * ss[ BOOST_CONTEXT_SEGMENTS];
    __splitstack_getcontext( ss);
    void * const fctx = inline_switch( to, vp, fn);
    __splitstack_setcontext( ss);
    transfer_t t = { fctx, vp };
    if ( nullptr != fn) [[unlikely]] {
        t = fn( t);
    }
    return t;
}

// Starts a new context, which takes its record in fiber_entry() and switches back.
// fiber_entry() has to run in the split-stack context of the new stack.
[[gnu::always_inline]] inline
fcontext_t fiber_start( fcontext_t const fctx, void * record, stack_context & sctx) {
    void * ss[ BOOST_CONTEXT_SEGMENTS];
    __splitstack_getcontext( ss);
    __splitstack_setcontext( sctx.segments_ctx);
    fcontext_t const started = jump_fcontext( fctx, record).fctx;
    __splitstack_setcontext( ss);
    return started;
}
#else
[[gnu::always_inline]] inline
transfer_t fiber_switch( fcontext_t const to, void * vp, transfer_t (* fn)( transfer_t) ) {
    return switch_fcontext( to, vp, fn);
}

[[gnu::always_inline]] inline
fcontext_t fiber_start( fcontext_t const fctx, void * record, stack_context &) {
    return jump_fcontext( fctx, record).fctx;
}
#endif

inline
transfer_t fiber_unwind( transfer_t t) {
    throw forced_unwind( t.fctx);
    return { nullptr, nullptr };
}

template< typename Rec >
transfer_t fiber_exit( transfer_t t) noexcept {
    Rec * rec = static_cast< Rec * >( t.data);
    // destroy context stack
    rec->deallocate();
    return { nullptr, nullptr };
}

template< typename Rec >
void fiber_entry( transfer_t t) noexcept {
    // transfer control structure to the context-stack
    Rec * rec = static_cast< Rec * >( t.data);
    assert( nullptr != t.fctx);
    assert( nullptr != rec);
    try {
        // jump back to `create_context()`
        t = fiber_switch( t.fctx, nullptr, nullptr);
        // start executing
        t.fctx = rec->run( t.fctx);
    } catch ( forced_unwind const& ex) {
        t = { ex.fctx, nullptr };
    }
    assert( nullptr != t.fctx);
    // destroy context-stack of `this`context on next context
    ontop_fcontext( t.fctx, rec, fiber_exit< Rec >);
    assert( false && "context already terminated");
}

template< typename Ctx, typename Fn >
transfer_t fiber_ontop( transfer_t t) {
    assert( nullptr != t.data);
    // the callable lives in the frame of resume_with() and is used only once
    auto p = std::move( *static_cast< Fn * >( t.data) );
    t.data = nullptr;
    // execute function, pass fiber via reference
    Ctx c = p( Ctx{ t.fctx } );
    return { std::exchange( c.fctx_, nullptr), nullptr };
}

template< typename Ctx, typename StackAlloc, typename Fn >
class fiber_record {
private:
    stack_context                                       sctx_;
    typename std::decay< Fn >::type                     fn_;
    typename std::decay< StackAlloc >::type             salloc_;

    static void destroy( fiber_record * p) noexcept {
        typename std::decay< StackAlloc >::type salloc = std::move( p->salloc_);
        stack_context sctx = p->sctx_;
        // deallocate fiber_record
        p->~fiber_record();
        // destroy stack with stack allocator
        salloc.deallocate( sctx);
    }

public:
    fiber_record( stack_context sctx, StackAlloc && salloc,
            Fn && fn) :
        sctx_( sctx),
        fn_( std::forward< Fn >( fn) ),
        salloc_( std::forward< StackAlloc >( salloc)) {
    }

    fiber_record( fiber_record const&) = delete;
    fiber_record & operator=( fiber_record const&) = delete;

    void deallocate() noexcept {
        destroy( this);
    }

    fcontext_t run( fcontext_t fctx) {
        // invoke context-function
        Ctx c = std::invoke( fn_, Ctx{ fctx } );
        return std::exchange( c.fctx_, nullptr);
    }
};

template< typename Record, typename StackAlloc, typename Fn >
fcontext_t create_fiber1( StackAlloc && salloc, Fn && fn) {
    auto sctx = salloc.allocate();
    // reserve space for control structure
    void * storage = reinterpret_cast< void * >(
            ( reinterpret_cast< uintptr_t >( sctx.sp) - static_cast< uintptr_t >( sizeof( Record) ) )
            & ~static_cast< uintptr_t >( 0xff) );
    // placement new for control structure on context stack
    Record * record;
    try {
        record = new ( storage) Record{
                sctx, std::forward< StackAlloc >( salloc), std::forward< Fn >( fn) };
    } catch (...) {
        // `fn` or the stack allocator could not be copied or moved: release the stack
        salloc.deallocate( sctx);
        throw;
    }
    // 64byte gab between control structure and stack top
    // should be 16byte aligned
    void * stack_top = reinterpret_cast< void * >(
            reinterpret_cast< uintptr_t >( storage) - static_cast< uintptr_t >( 64) );
    void * stack_bottom = reinterpret_cast< void * >(
            reinterpret_cast< uintptr_t >( sctx.sp) - static_cast< uintptr_t >( sctx.size) );
    // create fast-context
    const std::size_t size = reinterpret_cast< uintptr_t >( stack_top) - reinterpret_cast< uintptr_t >( stack_bottom);

    const fcontext_t fctx = make_fcontext( stack_top, size, & fiber_entry< Record >);
    assert( nullptr != fctx);
    // transfer control structure to context-stack
    return fiber_start( fctx, record, sctx);
}

template< typename Record, typename StackAlloc, typename Fn >
fcontext_t create_fiber2( preallocated palloc, StackAlloc && salloc, Fn && fn) {
    // reserve space for control structure
    void * storage = reinterpret_cast< void * >(
            ( reinterpret_cast< uintptr_t >( palloc.sp) - static_cast< uintptr_t >( sizeof( Record) ) )
            & ~ static_cast< uintptr_t >( 0xff) );
    // placwment new for control structure on context-stack
    Record * record;
    try {
        record = new ( storage) Record{
                palloc.sctx, std::forward< StackAlloc >( salloc), std::forward< Fn >( fn) };
    } catch (...) {
        // `fn` or the stack allocator could not be copied or moved: release the stack
        salloc.deallocate( palloc.sctx);
        throw;
    }
    // 64byte gab between control structure and stack top
    void * stack_top = reinterpret_cast< void * >(
            reinterpret_cast< uintptr_t >( storage) - static_cast< uintptr_t >( 64) );
    void * stack_bottom = reinterpret_cast< void * >(
            reinterpret_cast< uintptr_t >( palloc.sctx.sp) - static_cast< uintptr_t >( palloc.sctx.size) );
    // create fast-context
    const std::size_t size = reinterpret_cast< uintptr_t >( stack_top) - reinterpret_cast< uintptr_t >( stack_bottom);

    const fcontext_t fctx = make_fcontext( stack_top, size, & fiber_entry< Record >);
    assert( nullptr != fctx);
    // transfer control structure to context-stack
    return fiber_start( fctx, record, palloc.sctx);
}

} // namespace detail

class fiber {
private:
    template< typename Ctx, typename StackAlloc, typename Fn >
    friend class detail::fiber_record;

    template< typename Ctx, typename Fn >
    friend detail::transfer_t
    detail::fiber_ontop( detail::transfer_t);

    detail::fcontext_t  fctx_{ nullptr };

    fiber( detail::fcontext_t fctx) noexcept :
        fctx_{ fctx } {
    }

public:
    fiber() noexcept = default;

    template< typename Fn, typename = detail::disable_overload< fiber, Fn > >
    fiber( Fn && fn) :
        fiber{ std::allocator_arg, default_stack(), std::forward< Fn >( fn) } {
    }

    template< typename StackAlloc, typename Fn >
    fiber( std::allocator_arg_t, StackAlloc && salloc, Fn && fn) :
        fctx_{ detail::create_fiber1< detail::fiber_record< fiber, StackAlloc, Fn > >(
                std::forward< StackAlloc >( salloc), std::forward< Fn >( fn) ) } {
    }

    template< typename StackAlloc, typename Fn >
    fiber( std::allocator_arg_t, preallocated palloc, StackAlloc && salloc, Fn && fn) :
        fctx_{ detail::create_fiber2< detail::fiber_record< fiber, StackAlloc, Fn > >(
                palloc, std::forward< StackAlloc >( salloc), std::forward< Fn >( fn) ) } {
    }

    ~fiber() {
        if ( nullptr != fctx_) [[unlikely]] {
            [[maybe_unused]] detail::manage_exception_state exstate;
            detail::fiber_switch(
                    std::exchange( fctx_, nullptr),
                   nullptr,
                   detail::fiber_unwind);
        }
    }

    fiber( fiber && other) noexcept {
        swap( other);
    }

    fiber & operator=( fiber && other) noexcept {
        if ( this != & other) [[likely]] {
            fiber tmp = std::move( other);
            swap( tmp);
        }
        return * this;
    }

    fiber( fiber const& other) noexcept = delete;
    fiber & operator=( fiber const& other) noexcept = delete;

    [[gnu::always_inline]] inline fiber resume() && {
        assert( nullptr != fctx_);
        [[maybe_unused]] detail::manage_exception_state exstate;
        return { detail::fiber_switch(
                    std::exchange( fctx_, nullptr),
                    nullptr, nullptr).fctx };
    }

    template< typename Fn >
    [[gnu::always_inline]] inline fiber resume_with( Fn && fn) && {
        assert( nullptr != fctx_);
        auto p = std::forward< Fn >( fn);
        [[maybe_unused]] detail::manage_exception_state exstate;
        return { detail::fiber_switch(
                    std::exchange( fctx_, nullptr),
                    & p,
                    detail::fiber_ontop< fiber, decltype(p) >).fctx };
    }

    explicit operator bool() const noexcept {
        return nullptr != fctx_;
    }

    bool operator!() const noexcept {
        return nullptr == fctx_;
    }

    bool operator==( fiber const& other) const noexcept {
        return fctx_ == other.fctx_;
    }

    bool operator!=( fiber const& other) const noexcept {
        return ! ( other == * this);
    }

    bool operator<( fiber const& other) const noexcept {
        return fctx_ < other.fctx_;
    }

    bool operator>( fiber const& other) const noexcept {
        return other < * this;
    }

    bool operator<=( fiber const& other) const noexcept {
        return ! ( other < * this);
    }

    bool operator>=( fiber const& other) const noexcept {
        return ! ( * this < other);
    }

    template< typename charT, class traitsT >
    friend std::basic_ostream< charT, traitsT > &
    operator<<( std::basic_ostream< charT, traitsT > & os, fiber const& other) {
        if ( nullptr != other.fctx_) {
            return os << other.fctx_;
        } else {
            return os << "{not-a-context}";
        }
    }

    void swap( fiber & other) noexcept {
        std::swap( fctx_, other.fctx_);
    }
};

inline
void swap( fiber & l, fiber & r) noexcept {
    l.swap( r);
}

typedef fiber fiber_context;

}}

#endif // BOOST_CONTEXT_FIBER_H
