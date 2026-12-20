
//          Copyright Oliver Kowalke 2026.
// Distributed under the Boost Software License, Version 1.0.
//    (See accompanying file LICENSE_1_0.txt or copy at
//          http://www.boost.org/LICENSE_1_0.txt)

// A fiber on a stack passed to the constructor uses that stack only, and the stack does
// not grow, also not with BOOST_USE_SEGMENTED_STACKS: the page below the stack is
// inaccessible, and a fiber that overflows its stack faults in that page. The signal
// handler, which runs on a stack of its own, ends the program with exit status 0 if the
// fault is in that page; a program that returns fails.

#include <experimental/fiber_context>

// Not on SPARC: the register windows of the frames that overflowed can not be saved to the
// exhausted stack, so the process is killed before the handler runs.
#if ( defined(__linux__) || ( defined(__APPLE__) && defined(__MACH__) ) ) && ! defined(__sparc__)

#include <cstddef>
#include <cstdlib>
#include <cstring>
#include <span>
#include <utility>

#include <signal.h>
#include <sys/mman.h>
#include <unistd.h>

namespace ctx = std::experimental;

namespace {

std::byte * guard = nullptr;
std::size_t page = 0;
char handler_stack[ 64 * 1024];

void fault( int, siginfo_t * info, void *) {
    std::byte const * const addr = static_cast< std::byte const * >( info->si_addr);
    std::_Exit( guard <= addr && addr < guard + page ? 0 : 3);
}

char * volatile frame_sink = nullptr;

// Every frame keeps 1 KiB on the stack, less than a page: the first write of the frame
// that overflows the stack lands in the inaccessible page, not below it.
[[gnu::noinline]] int frames( int n) {
    char buf[ 1024];
    std::memset( buf, n, sizeof( buf) );
    frame_sink = buf;
    int const below = 0 < n ? frames( n - 1) : 0;
    frame_sink = nullptr;
    return below + buf[ 0];
}

}

int main() {
    page = static_cast< std::size_t >( ::sysconf( _SC_PAGESIZE) );
    std::size_t const size = 64 * 1024;
    void * const base = ::mmap( nullptr, page + size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
    if ( MAP_FAILED == base || 0 != ::mprotect( base, page, PROT_NONE) ) {
        return 2;
    }
    guard = static_cast< std::byte * >( base);

    stack_t ss{};
    ss.ss_sp = handler_stack;
    ss.ss_size = sizeof( handler_stack);
    struct sigaction sa{};
    sa.sa_sigaction = fault;
    sa.sa_flags = SA_SIGINFO | SA_ONSTACK;
    sigemptyset( & sa.sa_mask);
    // Linux reports the fault as SIGSEGV, macOS as SIGBUS
    if ( 0 != ::sigaltstack( & ss, nullptr) || 0 != ::sigaction( SIGSEGV, & sa, nullptr) ||
         0 != ::sigaction( SIGBUS, & sa, nullptr) ) {
        return 2;
    }

    ctx::fiber_context f{
        []( ctx::fiber_context && caller) {
            // 1 MiB on a stack of 64 KiB
            frames( 1024);
            return std::move( caller);
        },
        std::span< std::byte >{ guard + page, size },
        []( std::span< std::byte >) noexcept {} };
    f = std::move( f).resume();
    return 1;
}

#else

int main() {
    return 0;
}

#endif
