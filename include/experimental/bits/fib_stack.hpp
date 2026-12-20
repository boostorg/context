
//          Copyright Oliver Kowalke 2026.
// Distributed under the Boost Software License, Version 1.0.
//    (See accompanying file LICENSE_1_0.txt or copy at
//          http://www.boost.org/LICENSE_1_0.txt)

#ifndef BOOST_CONTEXT_DETAIL_FIBER_STACK_H
#define BOOST_CONTEXT_DETAIL_FIBER_STACK_H

#include <cstddef>
#include <cstdlib>
#include <new>
#include <span>

#include <experimental/bits/fib_config.hpp>

#if defined(BOOST_USE_SEGMENTED_STACKS)
// the split-stack functions of libgcc
extern "C" {
void * __splitstack_makecontext( std::size_t, void * [BOOST_CONTEXT_SEGMENTS], std::size_t *);

void __splitstack_releasecontext( void * [BOOST_CONTEXT_SEGMENTS]);

void __splitstack_block_signals_context( void * [BOOST_CONTEXT_SEGMENTS], int * new_value, int * old_value);

void __splitstack_getcontext( void * [BOOST_CONTEXT_SEGMENTS]);

void __splitstack_setcontext( void * [BOOST_CONTEXT_SEGMENTS]);
}
#else
# if defined(BOOST_CONTEXT_USE_MAP_STACK)
extern "C" {
#include <sys/mman.h>
}
# endif
# if defined(BOOST_USE_VALGRIND)
#  include <valgrind/valgrind.h>
# endif
#endif

namespace std {
namespace experimental {
namespace detail {

// Length of the stack that fiber_context( F && entry) allocates: of the fixed-size stack, or
// with BOOST_USE_SEGMENTED_STACKS the least length of the first segment of the segmented
// stack.
inline constexpr std::size_t fiber_default_stack_size = 128 * 1024;

// The stack of a fiber_context constructed without a stack, and the deleter_copy that
// releases it: a fixed-size stack, or with BOOST_USE_SEGMENTED_STACKS a segmented stack,
// which libgcc grows on demand in code compiled with -fsplit-stack.
class fiber_default_stack {
public:
#if defined(BOOST_USE_SEGMENTED_STACKS)
    // Allocates the first segment. Throws std::bad_alloc if libgcc returns none.
    std::span< std::byte > allocate() {
        std::size_t size = 0;
        void * const vp = __splitstack_makecontext( fiber_default_stack_size, segments_, & size);
        if ( nullptr == vp) {
            throw std::bad_alloc{};
        }
        // libgcc does not block the signals while it adds a segment
        int off = 0;
        __splitstack_block_signals_context( segments_, & off, nullptr);
        return { static_cast< std::byte * >( vp), size };
    }

    // releases all segments
    void operator()( std::span< std::byte >) noexcept {
        __splitstack_releasecontext( segments_);
    }

    // the split-stack context a fiber on the stack starts in
    void ** segments() noexcept {
        return segments_;
    }

private:
    void *      segments_[ BOOST_CONTEXT_SEGMENTS]{};
#else
    // Allocates the stack. Throws std::bad_alloc if there is no memory.
    std::span< std::byte > allocate() {
# if defined(BOOST_CONTEXT_USE_MAP_STACK)
        void * const vp = ::mmap( nullptr, fiber_default_stack_size, PROT_READ | PROT_WRITE,
                                  MAP_PRIVATE | MAP_ANON | MAP_STACK, -1, 0);
        if ( MAP_FAILED == vp) {
            throw std::bad_alloc{};
        }
# else
        void * const vp = std::malloc( fiber_default_stack_size);
        if ( nullptr == vp) {
            throw std::bad_alloc{};
        }
# endif
        std::span< std::byte > const stack{ static_cast< std::byte * >( vp), fiber_default_stack_size };
# if defined(BOOST_USE_VALGRIND)
        valgrind_stack_id_ = VALGRIND_STACK_REGISTER( stack.data(), stack.data() + stack.size() );
# endif
        return stack;
    }

    // releases the stack that allocate() returned
    void operator()( std::span< std::byte > stack) noexcept {
# if defined(BOOST_USE_VALGRIND)
        VALGRIND_STACK_DEREGISTER( valgrind_stack_id_);
# endif
# if defined(BOOST_CONTEXT_USE_MAP_STACK)
        ::munmap( stack.data(), stack.size() );
# else
        std::free( stack.data() );
# endif
    }

    // no split-stack context: the stack does not grow
    void ** segments() noexcept {
        return nullptr;
    }

# if defined(BOOST_USE_VALGRIND)
private:
    unsigned    valgrind_stack_id_{ 0 };
# endif
#endif
};

}}}

#endif // BOOST_CONTEXT_DETAIL_FIBER_STACK_H
