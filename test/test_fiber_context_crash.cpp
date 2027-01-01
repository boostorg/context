
//          Copyright Oliver Kowalke 2026.
// Distributed under the Boost Software License, Version 1.0.
//    (See accompanying file LICENSE_1_0.txt or copy at
//          http://www.boost.org/LICENSE_1_0.txt)

// Windows: an access violation in a fiber ends the program like one on the stack of main(),
// with the code of the exception as exit status. So it does if __try guards the resume: the
// handler belongs to another stack. A walk along the stack of a fiber ends at the entry of
// the fiber and does not go on in the function that has resumed it.
//
// The unwinder stops at the stack base that the TEB contains. If the outermost frame does
// not end there, an access violation can hang the program, although the return-address of
// this frame is null (seen with Wine on arm64). If the unwinder leaves the stack, it calls
// the handlers of other functions or faults itself.
//
// The program runs itself as a child process, whose argument is the place of the access
// violation; a child that hangs fails. The test is a no-op elsewhere.

#include <experimental/fiber_context>

#if defined(_WIN32)

#include <cstddef>
#include <string>
#include <utility>

#include <windows.h>

#include "check.hpp"

namespace ctx = std::experimental;

// outermost frame of each fiber, declared like in src/fcontext.cpp
extern "C" char const boost_context_inline_trampoline[];

namespace {

[[gnu::noinline]] void access_violation() {
    // GCC 14 removes the write if only the pointer is volatile
    int volatile * volatile null = nullptr;
    *null = 1;
}

// resumes a fiber that calls `fn`
template< typename Fn >
void in_fiber( Fn fn) {
    ctx::fiber_context f{ [fn]( ctx::fiber_context && caller) {
        fn();
        return std::move( caller);
    }};
    f = std::move( f).resume();
}

#if defined(_MSC_VER)
// The switch is part of the function with __try, which must not have objects with
// destructors. The last call before the switch is inside of the guarded block, too.
int guarded( char * stack, std::size_t size) {
    __try {
        ctx::detail::jump_fcontext(
            ctx::detail::make_fcontext( stack + size, size, []( ctx::detail::transfer_t) { access_violation(); }),
            nullptr);
    } __except( EXCEPTION_EXECUTE_HANDLER) {
        return 4;
    }
    return 3;
}
#endif

// the child process, returns if the access violation has not ended it
int child( std::string const& place) {
    // neither a dialog nor an error report
    ::SetErrorMode( SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
    if ( "main" == place) {
        access_violation();
    } else if ( "fiber" == place) {
        in_fiber( access_violation);
#if defined(_MSC_VER)
    } else if ( "guarded" == place) {
        static char stack[ 256 * 1024];
        return guarded( stack, sizeof( stack) );
#endif
    }
    return 3;
}

// exit status of a child process, WAIT_TIMEOUT if it hangs
DWORD exit_status( char const * place) {
    static char self[ 32768];
    ::GetModuleFileNameA( nullptr, self, sizeof( self) );
    std::string command = std::string{ "\"" } + self + "\" " + place;
    STARTUPINFOA si{};
    si.cb = sizeof( si);
    PROCESS_INFORMATION pi{};
    if ( ! ::CreateProcessA( self, command.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, & si, & pi) ) {
        return ::GetLastError();
    }
    if ( WAIT_OBJECT_0 != ::WaitForSingleObject( pi.hProcess, 60 * 1000) ) {
        ::TerminateProcess( pi.hProcess, WAIT_TIMEOUT);
        ::WaitForSingleObject( pi.hProcess, INFINITE);
    }
    DWORD status = 0;
    ::GetExitCodeProcess( pi.hProcess, & status);
    ::CloseHandle( pi.hThread);
    ::CloseHandle( pi.hProcess);
    return status;
}

void test_access_violation() {
    CHECK_EQUAL( EXCEPTION_ACCESS_VIOLATION, exit_status( "main") );
    CHECK_EQUAL( EXCEPTION_ACCESS_VIOLATION, exit_status( "fiber") );
#if defined(_MSC_VER)
    CHECK_EQUAL( EXCEPTION_ACCESS_VIOLATION, exit_status( "guarded") );
#endif
}

#if defined(_WIN64)
// address of the function that contains `pc`
ULONG_PTR function( void const * pc) {
    ULONG_PTR base = 0;
    auto const * const entry = ::RtlLookupFunctionEntry( reinterpret_cast< ULONG_PTR >( pc), & base, nullptr);
    return nullptr != entry ? base + entry->BeginAddress : 0;
}

void test_stack_walk() {
    int const max = 62;
    void * frames[ max];
    int n = 0;
    in_fiber( [&frames,&n]() { n = ::CaptureStackBackTrace( 0, max, frames, nullptr); });
    CHECK( 0 < n && n < max);
    ULONG_PTR const trampoline = function( boost_context_inline_trampoline);
    ULONG_PTR const outermost = 0 < n ? function( frames[ n - 1]) : 0;
    CHECK_EQUAL( trampoline, outermost);
}
#endif

}

int main( int argc, char * argv[]) {
    if ( 2 == argc) {
        return child( argv[ 1]);
    }
    test_access_violation();
#if defined(_WIN64)
    test_stack_walk();
#endif
    return test::report_errors();
}

#else

int main() {
    return 0;
}

#endif
