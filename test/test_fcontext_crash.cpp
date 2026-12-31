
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
// unwinder leaves the stack, it calls the handlers of other functions or faults itself.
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

#include <boost/context/detail/fcontext.hpp>
#include <boost/context/fiber.hpp>

namespace ctx = boost::context;

namespace {

char stack[ 256 * 1024];

ctx::detail::fcontext_t make( void (* fn)( ctx::detail::transfer_t) ) {
    return ctx::detail::make_fcontext( stack + sizeof( stack), sizeof( stack), fn);
}

BOOST_NOINLINE void access_violation() {
    int * volatile null = nullptr;
    * null = 1;
}

#if defined(_MSC_VER)
void crash( ctx::detail::transfer_t) {
    access_violation();
}

// The function with __try contains the switch (inline assembly) and must not have objects
// with destructors. The last call before the switch is inside of the guarded block, too.
int guarded() {
    __try {
        ctx::detail::jump_fcontext( make( crash), nullptr);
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
        ctx::fiber f{ []( ctx::fiber && caller) {
            access_violation();
            return std::move( caller);
        }};
        f = std::move( f).resume();
#if defined(_MSC_VER)
    } else if ( "guarded" == place) {
        return guarded();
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
# elif defined(_M_ARM64) || defined(__aarch64__)
    // walk() and the trampoline
    BOOST_TEST_LE( depth, 2);
# else
    // The assembler sources for x86_64 do not describe the frame of the trampoline: the
    // unwinder can take a register that walk() has saved in its home space for another
    // return-address. The walk has to end nevertheless.
    BOOST_TEST_LT( depth, 62);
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
