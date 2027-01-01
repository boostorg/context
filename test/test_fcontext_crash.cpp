
//          Copyright Oliver Kowalke 2026.
// Distributed under the Boost Software License, Version 1.0.
//    (See accompanying file LICENSE_1_0.txt or copy at
//          http://www.boost.org/LICENSE_1_0.txt)

// Windows: an access violation in a context ends the program like one on the stack of
// main(), with the code of the exception as exit status. So it does if __try guards the
// resume: the handler belongs to another stack. A walk along the stack of a context ends at
// the entry of the context and does not go on in the function that has resumed it.
//
// The unwinder stops at the stack base that the TEB contains. If the outermost frame does
// not end there, an access violation can hang the program (seen with Wine on arm64). If the
// unwinder leaves the stack, it calls the handlers of other functions or faults itself. If
// the frame is not described (x86_64), it takes old return-addresses on the stack for frames
// and calls the handlers of these functions.
//
// The program runs itself as a child process, whose argument is the place of the access
// violation; a child that hangs fails. The test is a no-op elsewhere, and with WinFiber,
// where the outermost frame belongs to the system.

#include <boost/config.hpp>
#include <boost/core/lightweight_test.hpp>

#if defined(_WIN32) && ! defined(BOOST_USE_WINFIB)

#include <cstddef>
#include <string>
#include <utility>

#include <windows.h>
#if defined(_MSC_VER)
# include <intrin.h>
# define BOOST_CONTEXT_TEST_RETURN_ADDRESS _ReturnAddress()
#else
# define BOOST_CONTEXT_TEST_RETURN_ADDRESS __builtin_return_address( 0)
#endif

#include <boost/context/detail/fcontext.hpp>
#include <boost/context/fiber.hpp>

namespace ctx = boost::context;

namespace {

std::size_t const stack_size = 256 * 1024;
void * stack[ stack_size / sizeof( void *)];

// A used stack contains old return-addresses. Here it is the one of this function: guarded()
// calls it inside of its guarded block.
BOOST_NOINLINE ctx::detail::fcontext_t make( void (* fn)( ctx::detail::transfer_t) ) {
    for ( void *& p : stack) {
        p = BOOST_CONTEXT_TEST_RETURN_ADDRESS;
    }
    return ctx::detail::make_fcontext( stack + stack_size / sizeof( void *), stack_size, fn);
}

BOOST_NOINLINE void access_violation() {
    // GCC 14 removes the write if only the pointer is volatile
    int volatile * volatile null = nullptr;
    * null = 1;
}

#if defined(_MSC_VER)
void crash( ctx::detail::transfer_t) {
    access_violation();
}

ctx::detail::transfer_t ontop_crash( ctx::detail::transfer_t t) {
    access_violation();
    return t;
}

// The guarded block does not belong to the stack of the context, its filter must not be
// called. After that nothing is certain: end the process with an exit status of its own.
int filter() {
    ::TerminateProcess( ::GetCurrentProcess(), 4);
    return EXCEPTION_EXECUTE_HANDLER;
}

// The function with __try contains the switch (inline assembly) and must not have objects
// with destructors. The last call before the switch is inside of the guarded block, too.
int guarded( bool ontop) {
    __try {
        if ( ontop) {
            // the ontop-function runs on a context that has not run yet
            ctx::detail::ontop_fcontext( make( crash), nullptr, ontop_crash);
        } else {
            ctx::detail::jump_fcontext( make( crash), nullptr);
        }
    } __except( filter() ) {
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
        ctx::fiber f{ []( ctx::fiber && caller) {
            access_violation();
            return std::move( caller);
        }};
        f = std::move( f).resume();
#if defined(_MSC_VER)
    } else if ( "guarded" == place || "ontop" == place) {
        return guarded( "ontop" == place);
#endif
    }
    return 3;
}

// exit status of a child process, WAIT_TIMEOUT if it hangs
DWORD exit_status( char const * place) {
    static char self[ 32768];
    ::GetModuleFileNameA( nullptr, self, sizeof( self) );
    std::string command = std::string{ "\"" } + self + "\" " + place;
    STARTUPINFOA si = {};
    si.cb = sizeof( si);
    PROCESS_INFORMATION pi = {};
    if ( ! ::CreateProcessA( self, & command[ 0], nullptr, nullptr, FALSE, 0, nullptr, nullptr, & si, & pi) ) {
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
    BOOST_TEST_EQ( EXCEPTION_ACCESS_VIOLATION, exit_status( "main") );
    BOOST_TEST_EQ( EXCEPTION_ACCESS_VIOLATION, exit_status( "fiber") );
#if defined(_MSC_VER)
    BOOST_TEST_EQ( EXCEPTION_ACCESS_VIOLATION, exit_status( "guarded") );
    BOOST_TEST_EQ( EXCEPTION_ACCESS_VIOLATION, exit_status( "ontop") );
#endif
}

#if defined(_WIN64)
int depth = 0;

void walk( ctx::detail::transfer_t t) {
    void * frames[ 62];
# if defined(__aarch64__)
    // Windows follows the frame-pointers on arm64 (Wine does not). Clang for MinGW omits the
    // frame record, which contains the return-address, if the frame address is not used.
    void * volatile const frame = __builtin_frame_address( 0);
    static_cast< void >( frame);
# endif
    depth = ::CaptureStackBackTrace( 0, 62, frames, nullptr);
    ctx::detail::jump_fcontext( t.fctx, nullptr);
}

void test_stack_walk() {
    ctx::detail::jump_fcontext( make( walk), nullptr);
    BOOST_TEST_GE( depth, 1);
# if defined(BOOST_USE_INLINE_ASM)
    // walk(), boost_context_inline_entry() and the trampoline
    BOOST_TEST_LE( depth, 3);
# else
    // walk() and the trampoline
    BOOST_TEST_LE( depth, 2);
# endif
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
    return boost::report_errors();
}

#else

int main() {
    return 0;
}

#endif
