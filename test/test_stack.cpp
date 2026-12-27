
//          Copyright Oliver Kowalke 2026.
// Distributed under the Boost Software License, Version 1.0.
//    (See accompanying file LICENSE_1_0.txt or copy at
//          http://www.boost.org/LICENSE_1_0.txt)

// stack allocators: pooled_fixedsize_stack used by several threads, and (Linux)
// protected_fixedsize_stack when the guard-page can not be set up

#ifndef _GNU_SOURCE
# define _GNU_SOURCE
#endif

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <new>
#include <thread>
#include <vector>

#include <boost/config.hpp>
#include <boost/core/lightweight_test.hpp>

#include <boost/context/pooled_fixedsize_stack.hpp>
#include <boost/context/protected_fixedsize_stack.hpp>
#include <boost/context/stack_context.hpp>

#if defined(__linux__)
# include <cerrno>
# include <sys/mman.h>
# include <sys/syscall.h>
# include <unistd.h>
# define TEST_GUARD_PAGE_FAILURE
#endif

namespace ctx = boost::context;

// The copies of a pooled_fixedsize_stack share one pool. Each thread takes stacks from its
// copy, marks them and gives them back: a pool corrupted by concurrent use hands out a stack
// twice or crashes.
void test_pooled_threads() {
    // static: without /permissive- MSVC wants the lambda to capture const local variables
    static const std::size_t stack_size = 16 * 1024;
    static const int threads = 4, rounds = 5000, held = 8;
    ctx::pooled_fixedsize_stack salloc( stack_size, 4);
    std::atomic< int > errors{ 0 };
    std::atomic< bool > go{ false };
    std::vector< std::thread > ts;
    for ( int t = 0; t < threads; ++t) {
        ts.emplace_back( [salloc, t, &errors, &go]() mutable {
            while ( ! go.load() ) std::this_thread::yield();
            ctx::stack_context sctx[held];
            for ( int r = 0; r < rounds; ++r) {
                for ( int i = 0; i < held; ++i) {
                    sctx[i] = salloc.allocate();
                    if ( stack_size != sctx[i].size) ++errors;
                    // highest word of the stack: the pool links free chunks through the lowest
                    std::uintptr_t * mark = reinterpret_cast< std::uintptr_t * >(
                            static_cast< char * >( sctx[i].sp) - sizeof( std::uintptr_t) );
                    * mark = static_cast< std::uintptr_t >( t * 1000000 + r * held + i + 1);
                }
                for ( int i = 0; i < held; ++i) {
                    std::uintptr_t * mark = reinterpret_cast< std::uintptr_t * >(
                            static_cast< char * >( sctx[i].sp) - sizeof( std::uintptr_t) );
                    if ( static_cast< std::uintptr_t >( t * 1000000 + r * held + i + 1) != * mark) ++errors;
                    salloc.deallocate( sctx[i]);
                }
            }
        });
    }
    go = true;
    for ( std::thread & t : ts) t.join();
    BOOST_TEST_EQ( errors.load(), 0);
}

#if defined(TEST_GUARD_PAGE_FAILURE)
static bool fail_mprotect = false;
static int munmaps = 0;

// replace the functions of libc for this executable
extern "C" int mprotect( void * addr, std::size_t len, int prot) noexcept {
    if ( fail_mprotect) {
        errno = ENOMEM;
        return -1;
    }
    return static_cast< int >( ::syscall( SYS_mprotect, addr, len, prot) );
}

extern "C" int munmap( void * addr, std::size_t len) noexcept {
    ++munmaps;
    return static_cast< int >( ::syscall( SYS_munmap, addr, len) );
}

// no stack without its guard-page: allocate() throws and unmaps the memory
void test_guard_page_failure() {
    ctx::protected_fixedsize_stack salloc;
    munmaps = 0;
    ctx::stack_context sctx = salloc.allocate();
    BOOST_TEST( nullptr != sctx.sp);
    salloc.deallocate( sctx);
    BOOST_TEST_EQ( munmaps, 1);

    munmaps = 0;
    fail_mprotect = true;
    bool thrown = false;
    try {
        sctx = salloc.allocate();
    } catch ( std::bad_alloc const&) {
        thrown = true;
    }
    fail_mprotect = false;
    BOOST_TEST( thrown);
    BOOST_TEST_EQ( munmaps, 1);
}
#endif

int main() {
    test_pooled_threads();
#if defined(TEST_GUARD_PAGE_FAILURE)
    test_guard_page_failure();
#endif
    return boost::report_errors();
}
