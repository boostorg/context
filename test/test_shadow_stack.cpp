
//          Copyright Oliver Kowalke 2026.
// Distributed under the Boost Software License, Version 1.0.
//    (See accompanying file LICENSE_1_0.txt or copy at
//          http://www.boost.org/LICENSE_1_0.txt)

// The CET shadow stack code of fiber and continuation (-fcf-protection=full with
// SHADOW_STACK_SYSCALL), compiled with assertions. Running a context with a shadow stack
// needs a processor and a kernel with user shadow stacks, so only the path of a failed
// map_shadow_stack() is run: syscall() is replaced by a function that records the requested
// size and fails. The constructors must throw std::bad_alloc before a context is made and
// give the stack back to the allocator.

#ifndef _GNU_SOURCE
# define _GNU_SOURCE
#endif

#include <cerrno>
#include <cstdarg>
#include <cstddef>
#include <new>

#include <dlfcn.h>
#include <unistd.h>

#include <boost/core/lightweight_test.hpp>

#include <boost/context/continuation.hpp>
#include <boost/context/fiber.hpp>
#include <boost/context/fixedsize_stack.hpp>

namespace ctx = boost::context;

#if ! BOOST_CONTEXT_SHADOW_STACK
# error "BOOST_CONTEXT_SHADOW_STACK is not set"
#endif

static std::size_t requested_size = 0;
static int requests = 0;

// map_shadow_stack is system call 453 on x86_64, i386 and x32 Linux (the x32 kernel headers
// add __X32_SYSCALL_BIT, 0x40000000). The number itself is checked, not the
// __NR_map_shadow_stack macro of the headers under test, so a wrong number fails the test.
static bool is_map_shadow_stack( long number) {
    return 453 == ( number & ~0x40000000L);
}

// libstdc++ and libc call syscall() too: everything but map_shadow_stack is forwarded
extern "C" long syscall( long number, ...) noexcept {
    va_list ap;
    va_start( ap, number);
    long a[6];
    for ( int i = 0; i < 6; ++i) a[i] = va_arg( ap, long);
    va_end( ap);
    if ( is_map_shadow_stack( number) ) {
        requested_size = static_cast< std::size_t >( a[1]);
        ++requests;
        errno = ENOSYS;
        return -1;
    }
    typedef long ( * syscall_t)( long, ...);
    static syscall_t real = reinterpret_cast< syscall_t >( ::dlsym( RTLD_NEXT, "syscall") );
    return real( number, a[0], a[1], a[2], a[3], a[4], a[5]);
}

static int allocated = 0;
static int deallocated = 0;

struct counting_stack {
    ctx::fixedsize_stack    salloc;

    explicit counting_stack( std::size_t size) : salloc( size) {}

    ctx::stack_context allocate() {
        ++allocated;
        return salloc.allocate();
    }

    void deallocate( ctx::stack_context & sctx) noexcept {
        ++deallocated;
        salloc.deallocate( sctx);
    }
};

template< typename Fn >
bool throws_bad_alloc( Fn fn) {
    try {
        fn();
    } catch ( std::bad_alloc const&) {
        return true;
    }
    return false;
}

void test( std::size_t stack_size) {
    counting_stack salloc( stack_size);
    allocated = deallocated = requests = 0;

    BOOST_TEST( throws_bad_alloc( [&salloc]{
        ctx::fiber f{ std::allocator_arg, salloc, [](ctx::fiber && f) { return std::move( f); } };
    }) );
    BOOST_TEST( throws_bad_alloc( [&salloc]{
        ctx::stack_context sctx = salloc.allocate();
        ctx::fiber f{ std::allocator_arg, ctx::preallocated( sctx.sp, sctx.size, sctx), salloc,
                      [](ctx::fiber && f) { return std::move( f); } };
    }) );
    BOOST_TEST( throws_bad_alloc( [&salloc]{
        ctx::continuation c = ctx::callcc( std::allocator_arg, salloc,
                      [](ctx::continuation && c) { return std::move( c); } );
    }) );
    BOOST_TEST( throws_bad_alloc( [&salloc]{
        ctx::stack_context sctx = salloc.allocate();
        ctx::continuation c = ctx::callcc( std::allocator_arg,
                      ctx::preallocated( sctx.sp, sctx.size, sctx), salloc,
                      [](ctx::continuation && c) { return std::move( c); } );
    }) );

    BOOST_TEST_EQ( requests, 4);
    BOOST_TEST_EQ( allocated, 4);
    BOOST_TEST_EQ( deallocated, 4);
    // 1/32 of the stack, at least 4 KiB
    BOOST_TEST( 4096 <= requested_size);
    BOOST_TEST( requested_size <= ( stack_size / 32 > 4096 ? stack_size / 32 : 4096) );
    BOOST_TEST_EQ( requested_size % 8, 0u);
}

int main() {
    test( 128 * 1024);
    BOOST_TEST_EQ( requested_size, 4096u);
    test( 1024 * 1024);
    BOOST_TEST( requested_size > 4096);
    return boost::report_errors();
}
