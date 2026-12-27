
//          Copyright Oliver Kowalke 2017.
// Distributed under the Boost Software License, Version 1.0.
//    (See accompanying file LICENSE_1_0.txt or copy at
//          http://www.boost.org/LICENSE_1_0.txt)

#ifndef BOOST_CONTEXT_FIBER_H
#define BOOST_CONTEXT_FIBER_H

#include <boost/context/detail/config.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <exception>
#include <functional>
#include <memory>
#include <ostream>
#include <tuple>
#include <utility>

#include <boost/assert.hpp>
#include <boost/config.hpp>
#include <boost/intrusive_ptr.hpp>
#include <boost/core/ignore_unused.hpp>

#if defined(BOOST_NO_CXX14_STD_EXCHANGE)
#include <boost/context/detail/exchange.hpp>
#endif
#if defined(BOOST_NO_CXX17_STD_INVOKE)
#include <boost/context/detail/invoke.hpp>
#endif
#include <boost/context/detail/disable_overload.hpp>
#include <boost/context/detail/exception.hpp>
#include <boost/context/detail/fcontext.hpp>
#include <boost/context/detail/tuple.hpp>
#include <boost/context/fixedsize_stack.hpp>
#include <boost/context/flags.hpp>
#include <boost/context/preallocated.hpp>
#include <boost/context/segmented_stack.hpp>
#include <boost/context/stack_context.hpp>

#ifdef BOOST_HAS_ABI_HEADERS
# include BOOST_ABI_PREFIX
#endif

#if defined(__CET__) && defined(__unix__)
#  include <cet.h>
#  include <sys/mman.h>
#  include <unistd.h>
#  define SHSTK_ENABLED (__CET__ & 0x2)
#  define BOOST_CONTEXT_SHADOW_STACK (SHSTK_ENABLED && SHADOW_STACK_SYSCALL)
#  if !defined(__NR_map_shadow_stack)
#    define __NR_map_shadow_stack 453
#  endif
#ifndef SHADOW_STACK_SET_TOKEN
#  define SHADOW_STACK_SET_TOKEN 0x1
#endif
#endif

#if defined(BOOST_MSVC)
# pragma warning(push)
# pragma warning(disable: 4702)
#endif

// libstdc++ and libc++abi (also libcxxrt) keep the exception state of a thread in
// __cxa_eh_globals; not with the Microsoft C++ ABI
#if defined(__GLIBCPP__) || defined(__GLIBCXX__)
# define BOOST_CONTEXT_MANAGE_EXCEPTION_STATE
#elif defined(_LIBCPP_VERSION) && ! defined(_LIBCPP_ABI_MICROSOFT) && ! defined(_MSC_VER) && defined(__has_include)
# if __has_include(<cxxabi.h>)
#  define BOOST_CONTEXT_MANAGE_EXCEPTION_STATE
# endif
#endif

// the ARM EHABI runtimes also keep the exceptions whose cleanups are running
#if defined(__arm__) && defined(__ARM_EABI__) && ! defined(__USING_SJLJ_EXCEPTIONS__) && \
    ! defined(__ARM_DWARF_EH__) && ! defined(__APPLE__)
# define BOOST_CONTEXT_EH_GLOBALS_PROPAGATING
#endif

#if ! defined(BOOST_CONTEXT_MANAGE_EXCEPTION_STATE)
namespace boost {
namespace context {
namespace detail {

// manage_exception_state is a dummy struct unless we have specific support
struct manage_exception_state {
};

} // namespace detail
} // namespace context
} // namespace boost

#else // libstdc++, libc++abi
#include <cxxabi.h>

namespace __cxxabiv1 {
struct __cxa_eh_globals {
    void *       caughtExceptions;
    unsigned int uncaughtExceptions;
#if defined(BOOST_CONTEXT_EH_GLOBALS_PROPAGATING)
    void *       propagatingExceptions;
#endif
};

#if defined(_LIBCPP_VERSION)
// libc++abi and libcxxrt export __cxa_get_globals(), but <cxxabi.h> of libc++abi does not
// declare it. A name of our own for the symbol: a second declaration of __cxa_get_globals()
// does not compile if it has another exception specification than the first (Boost.Core
// declares it noexcept, libcxxrt does not).
extern "C" __cxa_eh_globals * boost_context_cxa_get_globals()
    __asm__( BOOST_STRINGIZE( __USER_LABEL_PREFIX__) "__cxa_get_globals");
#endif

// Gives every fiber an exception state of its own. The constructor runs before
// the switch: it saves the state of the fiber that is suspended and leaves an
// empty state to the fiber that is resumed. So when the suspended fiber is
// resumed, or unwound by an exception that a function executed on top of it
// throws (forced_unwind, resume_with()), the state holds only what happened
// since; the destructor adds the saved state to it. While the state is empty,
// both only test it.
class manage_exception_state {
public:
    manage_exception_state() noexcept {
        __cxa_eh_globals * globals = eh_globals();
        exception_state_ = * globals;
        if ( BOOST_UNLIKELY( ! empty() ) ) {
            globals->caughtExceptions = nullptr;
            globals->uncaughtExceptions = 0;
#if defined(BOOST_CONTEXT_EH_GLOBALS_PROPAGATING)
            globals->propagatingExceptions = nullptr;
#endif
        }
    }

    ~manage_exception_state() {
        if ( BOOST_UNLIKELY( ! empty() ) ) {
            __cxa_eh_globals * globals = eh_globals();
            globals->caughtExceptions = exception_state_.caughtExceptions;
            globals->uncaughtExceptions += exception_state_.uncaughtExceptions;
#if defined(BOOST_CONTEXT_EH_GLOBALS_PROPAGATING)
            // While an exception unwinds this fiber its own cleanup is on the list
            // and can not be linked to the saved ones from here; a fiber that was
            // suspended in a cleanup and is unwound keeps the current list.
            if ( nullptr == globals->propagatingExceptions) {
                globals->propagatingExceptions = exception_state_.propagatingExceptions;
            }
#endif
        }
    }

private:
    __cxa_eh_globals exception_state_;

    bool empty() const noexcept {
        return nullptr == exception_state_.caughtExceptions &&
#if defined(BOOST_CONTEXT_EH_GLOBALS_PROPAGATING)
               nullptr == exception_state_.propagatingExceptions &&
#endif
               0 == exception_state_.uncaughtExceptions;
    }

    static __cxa_eh_globals * eh_globals() noexcept {
        // __cxa_get_globals() is declared const, so the compiler may reuse its
        // result after the switch, but the fiber may be resumed in another
        // thread; a call through a volatile pointer is never reused
        // (libc++abi does not declare it noexcept)
#if defined(_LIBCPP_VERSION)
        static __cxa_eh_globals * ( * const volatile get)() = & boost_context_cxa_get_globals;
#else
        static __cxa_eh_globals * ( * const volatile get)() = & __cxa_get_globals;
#endif
        return get();
    }
};
} // namespace __cxxabiv1

namespace boost {
namespace context {
namespace detail {

using __cxxabiv1::manage_exception_state;

} // namespace detail
} // namespace context
} // namespace boost
#endif // BOOST_CONTEXT_MANAGE_EXCEPTION_STATE

namespace boost {
namespace context {
namespace detail {

inline
transfer_t fiber_unwind( transfer_t t) {
    throw forced_unwind( t.fctx);
    return { nullptr, nullptr };
}

template< typename Rec >
transfer_t fiber_exit( transfer_t t) noexcept {
    Rec * rec = static_cast< Rec * >( t.data);
#if BOOST_CONTEXT_SHADOW_STACK
    // destroy shadow stack
    std::size_t ss_size = *((unsigned long*)(reinterpret_cast< uintptr_t >( rec)- 16));
    long unsigned int ss_base = *((unsigned long*)(reinterpret_cast< uintptr_t >( rec)- 8));
    munmap((void *)ss_base, ss_size);
#endif
    // destroy context stack
    rec->deallocate();
    return { nullptr, nullptr };
}

template< typename Rec >
void fiber_entry( transfer_t t) noexcept {
    // transfer control structure to the context-stack
    Rec * rec = static_cast< Rec * >( t.data);
    BOOST_ASSERT( nullptr != t.fctx);
    BOOST_ASSERT( nullptr != rec);
    try {
        // jump back to `create_context()`
        t = jump_fcontext( t.fctx, nullptr);
        // start executing
        t.fctx = rec->run( t.fctx);
    } catch ( forced_unwind const& ex) {
        t = { ex.fctx, nullptr };
    }
    BOOST_ASSERT( nullptr != t.fctx);
    // destroy context-stack of `this`context on next context
    ontop_fcontext( t.fctx, rec, fiber_exit< Rec >);
    BOOST_ASSERT_MSG( false, "context already terminated");
}

template< typename Ctx, typename Fn >
transfer_t fiber_ontop( transfer_t t) {
    BOOST_ASSERT( nullptr != t.data);
    // the callable lives in the frame of resume_with() and is used only once
    auto p = std::move( *static_cast< Fn * >( t.data) );
    t.data = nullptr;
    // execute function, pass fiber via reference
    Ctx c = p( Ctx{ t.fctx } );
#if defined(BOOST_NO_CXX14_STD_EXCHANGE)
    return { exchange( c.fctx_, nullptr), nullptr };
#else
    return { std::exchange( c.fctx_, nullptr), nullptr };
#endif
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
#if defined(BOOST_NO_CXX17_STD_INVOKE)
        Ctx c = boost::context::detail::invoke( fn_, Ctx{ fctx } );
#else
        Ctx c = std::invoke( fn_, Ctx{ fctx } );
#endif
#if defined(BOOST_NO_CXX14_STD_EXCHANGE)
        return exchange( c.fctx_, nullptr);
#else
        return std::exchange( c.fctx_, nullptr);
#endif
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

#if BOOST_CONTEXT_SHADOW_STACK
    std::size_t ss_size = size >> 5;
    // align shadow stack to 8 bytes.
    ss_size = (ss_size + 7) & ~7;
    // Todo: shadow stack occupies at least 4KB
    ss_size = (ss_size > 4096) ? ss_size : 4096;
    // create shadow stack
    void *ss_base = (void *)syscall(__NR_map_shadow_stack, 0, ss_size, SHADOW_STACK_SET_TOKEN);
    if ( BOOST_UNLIKELY( MAP_FAILED == ss_base) ) {
        // destroys the control structure and the stack
        record->deallocate();
        throw std::bad_alloc();
    }
    unsigned long ss_sp = (unsigned long)ss_base + ss_size;
    /* pass the shadow stack pointer to make_fcontext
       i.e., link the new shadow stack with the new fcontext
       TODO should be a better way? */
    *((unsigned long*)(reinterpret_cast< uintptr_t >( stack_top)- 8)) = ss_sp;
    /* Todo: place shadow stack info in 64byte gap */
    *((unsigned long*)(reinterpret_cast< uintptr_t >( storage)- 8)) = (unsigned long) ss_base;
    *((unsigned long*)(reinterpret_cast< uintptr_t >( storage)- 16)) = ss_size;
#endif
    const fcontext_t fctx = make_fcontext( stack_top, size, & fiber_entry< Record >);
    BOOST_ASSERT( nullptr != fctx);
    // transfer control structure to context-stack
    return jump_fcontext( fctx, record).fctx;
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

#if BOOST_CONTEXT_SHADOW_STACK
    std::size_t ss_size = size >> 5;
    // align shadow stack to 8 bytes.
    ss_size = (ss_size + 7) & ~7;
    // Todo: shadow stack occupies at least 4KB
    ss_size = (ss_size > 4096) ? ss_size : 4096;
    // create shadow stack
    void *ss_base = (void *)syscall(__NR_map_shadow_stack, 0, ss_size, SHADOW_STACK_SET_TOKEN);
    if ( BOOST_UNLIKELY( MAP_FAILED == ss_base) ) {
        // destroys the control structure and the stack
        record->deallocate();
        throw std::bad_alloc();
    }
    unsigned long ss_sp = (unsigned long)ss_base + ss_size;
    /* pass the shadow stack pointer to make_fcontext
       i.e., link the new shadow stack with the new fcontext
       TODO should be a better way? */
    *((unsigned long*)(reinterpret_cast< uintptr_t >( stack_top)- 8)) = ss_sp;
    /* Todo: place shadow stack info in 64byte gap */
    *((unsigned long*)(reinterpret_cast< uintptr_t >( storage)- 8)) = (unsigned long) ss_base;
    *((unsigned long*)(reinterpret_cast< uintptr_t >( storage)- 16)) = ss_size;
#endif
    const fcontext_t fctx = make_fcontext( stack_top, size, & fiber_entry< Record >);
    BOOST_ASSERT( nullptr != fctx);
    // transfer control structure to context-stack
    return jump_fcontext( fctx, record).fctx;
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
        fiber{ std::allocator_arg, fixedsize_stack(), std::forward< Fn >( fn) } {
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

#if defined(BOOST_USE_SEGMENTED_STACKS)
    template< typename Fn >
    fiber( std::allocator_arg_t, segmented_stack, Fn &&);

    template< typename StackAlloc, typename Fn >
    fiber( std::allocator_arg_t, preallocated, segmented_stack, Fn &&);
#endif

    ~fiber() {
        if ( BOOST_UNLIKELY( nullptr != fctx_) ) {
            detail::manage_exception_state exstate;
            boost::ignore_unused(exstate);
            detail::ontop_fcontext(
#if defined(BOOST_NO_CXX14_STD_EXCHANGE)
                    detail::exchange( fctx_, nullptr),
#else
                    std::exchange( fctx_, nullptr),
#endif
                   nullptr,
                   detail::fiber_unwind);
        }
    }

    fiber( fiber && other) noexcept {
        swap( other);
    }

    fiber & operator=( fiber && other) noexcept {
        if ( BOOST_LIKELY( this != & other) ) {
            fiber tmp = std::move( other);
            swap( tmp);
        }
        return * this;
    }

    fiber( fiber const& other) noexcept = delete;
    fiber & operator=( fiber const& other) noexcept = delete;

    BOOST_FORCEINLINE fiber resume() && {
        BOOST_ASSERT( nullptr != fctx_);
        detail::manage_exception_state exstate;
        boost::ignore_unused(exstate);
        return { detail::jump_fcontext(
#if defined(BOOST_NO_CXX14_STD_EXCHANGE)
                    detail::exchange( fctx_, nullptr),
#else
                    std::exchange( fctx_, nullptr),
#endif
                    nullptr).fctx };
    }

    template< typename Fn >
    BOOST_FORCEINLINE fiber resume_with( Fn && fn) && {
        BOOST_ASSERT( nullptr != fctx_);
        auto p = std::forward< Fn >( fn);
        detail::manage_exception_state exstate;
        boost::ignore_unused(exstate);
        return { detail::ontop_fcontext(
#if defined(BOOST_NO_CXX14_STD_EXCHANGE)
                    detail::exchange( fctx_, nullptr),
#else
                    std::exchange( fctx_, nullptr),
#endif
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

    #if !defined(BOOST_EMBTC)

    template< typename charT, class traitsT >
    friend std::basic_ostream< charT, traitsT > &
    operator<<( std::basic_ostream< charT, traitsT > & os, fiber const& other) {
        if ( nullptr != other.fctx_) {
            return os << other.fctx_;
        } else {
            return os << "{not-a-context}";
        }
    }

    #else

    template< typename charT, class traitsT >
    friend std::basic_ostream< charT, traitsT > &
    operator<<( std::basic_ostream< charT, traitsT > & os, fiber const& other);

    #endif

    void swap( fiber & other) noexcept {
        std::swap( fctx_, other.fctx_);
    }
};

#if defined(BOOST_EMBTC)

    template< typename charT, class traitsT >
    inline std::basic_ostream< charT, traitsT > &
    operator<<( std::basic_ostream< charT, traitsT > & os, fiber const& other) {
        if ( nullptr != other.fctx_) {
            return os << other.fctx_;
        } else {
            return os << "{not-a-context}";
        }
    }

#endif

inline
void swap( fiber & l, fiber & r) noexcept {
    l.swap( r);
}

typedef fiber fiber_context;

}}

#if defined(BOOST_MSVC)
# pragma warning(pop)
#endif

#ifdef BOOST_HAS_ABI_HEADERS
# include BOOST_ABI_SUFFIX
#endif

#endif // BOOST_CONTEXT_FIBER_H
