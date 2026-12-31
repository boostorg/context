
//          Copyright Oliver Kowalke 2026.
// Distributed under the Boost Software License, Version 1.0.
//    (See accompanying file LICENSE_1_0.txt or copy at
//          http://www.boost.org/LICENSE_1_0.txt)

// Regression test: make_fcontext must leave a *null* frame-pointer terminator in the initial
// context, so that a frame-pointer stack walker (macOS backtrace()/__thread_stack_pcs, sample,
// lldb, crash reporters) stops at the fiber entry instead of following an uninitialized frame
// pointer off the stack and crashing.
//
// We create a fiber on a stack that is poisoned with a pointer into a guard page and then, from
// inside the fiber, walk the frame-pointer chain the way such a walker does (dereferencing each
// frame). If make_fcontext leaves the terminator uninitialized, the walk reaches the poisoned
// slot and faults in the guard page (test crashes). With the terminator zeroed, the walk stops
// cleanly at the fiber entry and the test passes.
//
// Meaningful on arm64 (aapcs frame-pointer chain via x29) and on x86_64 inline-asm
// (ELF, Mach-O); a no-op elsewhere.

#include <boost/context/detail/fcontext.hpp>
#include <boost/core/lightweight_test.hpp>

#if defined(__aarch64__) || defined(__arm64__) || defined(_M_ARM64) || \
    ( defined(BOOST_USE_INLINE_ASM) && defined(__x86_64__) && ! defined(__ILP32__) && \
      ( defined(__ELF__) || ( defined(__APPLE__) && defined(__MACH__) ) ) )

#include <cstddef>
#include <cstdint>
#if defined(_WIN32)
# include <windows.h>
#else
# include <sys/mman.h>
#endif

// frame-pointer of the calling function
#if defined(_MSC_VER) && ! defined(__clang__)
# include <intrin.h>
# define BOOST_CONTEXT_TEST_FRAME_POINTER reinterpret_cast< void * >( __getReg( 29) )
#else
# define BOOST_CONTEXT_TEST_FRAME_POINTER __builtin_frame_address( 0)
#endif

namespace ctx = boost::context::detail;

// Maps `size + guard` bytes and makes the top `guard` bytes inaccessible; nullptr on failure.
static char * map_stack( std::size_t size, std::size_t guard) {
#if defined(_WIN32)
    char * base = static_cast< char * >(
        ::VirtualAlloc( nullptr, size + guard, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE) );
    DWORD old;
    if ( nullptr == base || ! ::VirtualProtect( base + size, guard, PAGE_NOACCESS, & old) ) {
        return nullptr;
    }
    return base;
#else
    void * p = ::mmap(
        nullptr, size + guard, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
    if ( MAP_FAILED == p || 0 != ::mprotect( static_cast< char * >( p) + size, guard, PROT_NONE) ) {
        return nullptr;
    }
    return static_cast< char * >( p);
#endif
}

// Walk the frame-pointer chain from the current frame, dereferencing each frame like a naive
// stack walker. A 0 terminator stops the walk; a poisoned (guard-page) terminator faults here.
// The loads are volatile: their results are unused, so an optimizer drops a plain walk.
static void walk_fiber_fp_chain( ctx::transfer_t t) {
    void * const volatile * fp =
        static_cast< void * const volatile * >( BOOST_CONTEXT_TEST_FRAME_POINTER);
    for ( int i = 0; i < 100000 && fp != nullptr; ++i) {
        void * saved_fp = fp[0];   // dereference: faults if fp points into the guard page
        void * saved_lr = fp[1];
        (void)saved_lr;
        fp = static_cast< void * const volatile * >( saved_fp);
    }
    ctx::jump_fcontext( t.fctx, nullptr);
}

int main() {
    const std::size_t size = 256 * 1024;
    const std::size_t page = 16 * 1024;

    // guard page directly above the usable stack: any read past the stack top faults here
    char * base = map_stack( size, page);
    BOOST_TEST( base != nullptr);
    if ( nullptr == base) {
        return boost::report_errors();
    }

    // Poison the whole usable stack with an (aligned) pointer into the guard page, so that an
    // *uninitialized* frame-pointer terminator would send the walk into the guard.
    const std::uintptr_t poison = reinterpret_cast< std::uintptr_t >( base + size + 64);
    for ( std::size_t i = 0; i < size / sizeof( std::uintptr_t); ++i)
        reinterpret_cast< std::uintptr_t * >( base)[ i] = poison;

    ctx::fcontext_t fctx = ctx::make_fcontext( base + size, size, walk_fiber_fp_chain);
    ctx::jump_fcontext( fctx, nullptr);   // crashes here if the terminator was not zeroed

    // Reached only if the frame-pointer walk terminated cleanly at the fiber entry.
    BOOST_TEST( true);
    return boost::report_errors();
}

#else

int main() { return 0; }

#endif
