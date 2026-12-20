
//          Copyright Oliver Kowalke 2009.
// Distributed under the Boost Software License, Version 1.0.
//    (See accompanying file LICENSE_1_0.txt or copy at
//          http://www.boost.org/LICENSE_1_0.txt)

#include <stdio.h>
#include <stdlib.h>

#include <cassert>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <stdexcept>
#include <string>
#include <utility>

#include "check.hpp"

#include <experimental/bits/fib_config.hpp>
#include <experimental/bits/fib_fcontext.hpp>

#if defined(BOOST_CONTEXT_USE_MAP_STACK)
extern "C" {
#include <sys/mman.h>
}
#endif

#if defined(_WIN32)
#include <windows.h>
#else
#include <sys/mman.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

template< std::size_t Max, std::size_t Default, std::size_t Min >
class simple_stack_allocator
{
public:
    static std::size_t maximum_stacksize()
    { return Max; }

    static std::size_t default_stacksize()
    { return Default; }

    static std::size_t minimum_stacksize()
    { return Min; }

    void * allocate( std::size_t size) const
    {
        assert( minimum_stacksize() <= size);
        assert( maximum_stacksize() >= size);

#if defined(BOOST_CONTEXT_USE_MAP_STACK)
        void * limit = ::mmap( 0, size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON | MAP_STACK, -1, 0);
        if ( limit == MAP_FAILED) {
            throw std::bad_alloc();
        }
#else
        void * limit = std::malloc( size);
        if ( ! limit) {
            throw std::bad_alloc();
        }
#endif

        return static_cast< char * >( limit) + size;
    }

    void deallocate( void * vp, std::size_t size) const
    {
        assert( vp);
        assert( minimum_stacksize() <= size);
        assert( maximum_stacksize() >= size);

        void * limit = static_cast< char * >( vp) - size;
#if defined(BOOST_CONTEXT_USE_MAP_STACK)
	::munmap( vp, size);
#else
        free( limit);
#endif
    }
};

typedef simple_stack_allocator<
            8 * 1024 * 1024, 64 * 1024, 8 * 1024
        >                                       stack_allocator;

namespace ctx = std::experimental::detail;

typedef simple_stack_allocator<
    8 * 1024 * 1024, // 8MB
    64 * 1024, // 64kB
    8 * 1024 // 8kB
>       stack_allocator;

int value1 = 0;
std::string value2;
double value3 = 0.;
void * value4 = 0;

void f1( ctx::transfer_t t) {
    ++value1;
    ctx::jump_fcontext( t.fctx, t.data);
}

void f3( ctx::transfer_t t_) {
    ++value1;
    ctx::transfer_t t = ctx::jump_fcontext( t_.fctx, 0);
    ++value1;
    ctx::jump_fcontext( t.fctx, t.data);
}

void f4( ctx::transfer_t t) {
    int i = 7;
    ctx::jump_fcontext( t.fctx, & i);
}

void f5( ctx::transfer_t t) {
    ctx::jump_fcontext( t.fctx, t.data);
}

void f6( ctx::transfer_t t_) {
    std::pair< int, int > data = * ( std::pair< int, int > * ) t_.data;
    int res = data.first + data.second;
    ctx::transfer_t t = ctx::jump_fcontext( t_.fctx, & res);
    data = * ( std::pair< int, int > *) t.data;
    res = data.first + data.second;
    ctx::jump_fcontext( t.fctx, & res);
}

void f7( ctx::transfer_t t) {
    try {
        throw std::runtime_error( * ( std::string *) t.data);
    } catch ( std::runtime_error const& e) {
        value2 = e.what();
    }
    ctx::jump_fcontext( t.fctx, t.data);
}

void f8( ctx::transfer_t t) {
    double d = * ( double *) t.data;
    d += 3.45;
    value3 = d;
    ctx::jump_fcontext( t.fctx, 0);
}

void f10( ctx::transfer_t t) {
    value1 = 3;
    ctx::jump_fcontext( t.fctx, 0);
}

void f9( ctx::transfer_t t) {
    std::cout << "f1: entered" << std::endl;
    stack_allocator alloc;
    void * sp = alloc.allocate( stack_allocator::default_stacksize());
    ctx::fcontext_t ctx = ctx::make_fcontext( sp, stack_allocator::default_stacksize(), f10);
    ctx::jump_fcontext( ctx, 0);
    ctx::jump_fcontext( t.fctx, 0);
}

ctx::transfer_t f11( ctx::transfer_t t_) {
    value4 = t_.data;
    ctx::transfer_t t = { t_.fctx, t_.data };
    return t;
}

void f12( ctx::transfer_t t_) {
    ctx::transfer_t t = ctx::jump_fcontext( t_.fctx, t_.data);
    value1 = * ( int *) t.data;
    ctx::jump_fcontext( t.fctx, t.data);
}

void f13( ctx::transfer_t t) {
    {
        double n1 = 0;
        double n2 = 0;
        sscanf("3.14 7.13", "%lf %lf", & n1, & n2);
        // CHECK_EQUAL compares two doubles; with x87 math in ISO mode (i386 GCC,
        // -std=c++23) n1 == 3.14 compares n1 with 3.14 in long double precision
        CHECK_EQUAL( 3.14, n1);
        CHECK_EQUAL( 7.13, n2);
    }
    {
        int n1=0;
        int n2=0;
        sscanf("1 23", "%d %d", & n1, & n2);
        CHECK( n1 == 1);
        CHECK( n2 == 23);
    }
    {
        int n1=0;
        int n2=0;
        sscanf("1 jjj 23", "%d %*[j] %d", & n1, & n2);
        CHECK( n1 == 1);
        CHECK( n2 == 23);
    }
    ctx::jump_fcontext( t.fctx, 0);
}

void f14( ctx::transfer_t t) {
    {
        const char *fmt = "sqrt(2) = %f";
        char buf[19];
        snprintf( buf, sizeof( buf), fmt, std::sqrt( 2) );
        CHECK( 0 < sizeof( buf) );
        CHECK_EQUAL( std::string("sqrt(2) = 1.41"), std::string( buf, 14) );
    }
    {
        std::uint64_t n = 0xbcdef1234567890;
        const char *fmt = "0x%016llX";
        char buf[100];
        snprintf( buf, sizeof( buf), fmt, n);
        CHECK_EQUAL( std::string("0x0BCDEF1234567890"), std::string( buf, 18) );
    }
    ctx::jump_fcontext( t.fctx, 0);
}

void set_value4( void * p) {
    value4 = p;
}

void see( void *, void *) {
}

void ( * volatile call_set_value4)( void *) = set_value4;
void ( * volatile call_see)( void *, void *) = see;

// ontop-function that returns another transfer_t than it gets. It is no leaf function, so
// on a context that has not run yet it saves its return address (and with some compilers
// its arguments) on the stack of that context. It stores its result in memory before a
// call that may see the result and the argument, and reads the argument after that call,
// so ontop_fcontext() must not pass the argument in the memory of the result. Its last
// call leaves the data of the argument, not of the result, in an argument register.
ctx::transfer_t f15( ctx::transfer_t t_) {
    ctx::transfer_t t = { t_.fctx, & value1 };
    call_see( & t_, & t);
    call_set_value4( t_.data);
    return t;
}

// context-function, entered with the transfer_t that f15 returns
void f16( ctx::transfer_t t_) {
    * ( int *) t_.data += 1;
    ctx::transfer_t t = ctx::jump_fcontext( t_.fctx, t_.data);
    * ( int *) t.data += 10;
    ctx::jump_fcontext( t.fctx, t.data);
}

void fill( volatile char * p, std::size_t n) {
    for ( std::size_t i = 0; i < n; ++i) {
        p[i] = static_cast< char >( i);
    }
}

void ( * volatile call_fill)( volatile char *, std::size_t) = fill;

// context-function that returns. A call fills a buffer in its frame, and it switches
// back once before it returns. With GCC and with Clang a frame of this shape made the
// code after the return crash when mips64 kept the global pointer of that code right
// below the stack-pointer the context-function starts with.
void f18( ctx::transfer_t t_) {
    volatile char buf[64];
    call_fill( buf, sizeof( buf));
    ctx::jump_fcontext( t_.fctx, t_.data);
}

// context-function whose argument needs a home in memory, because its address is passed
// on. Where the caller provides memory for the arguments (parameter save area of ppc64
// ELFv1, argument dump slots of sparc64, argument area of MIPS O32, shadow space of x86_64
// Windows), compilers put the home there, above the stack-pointer the function starts with.
void f19( ctx::transfer_t t) {
    call_see( & t, 0);
    ctx::jump_fcontext( t.fctx, t.data);
}

void test_setup() {
    stack_allocator alloc;
    void * sp = alloc.allocate( stack_allocator::default_stacksize() );
    ctx::fcontext_t ctx = ctx::make_fcontext( sp, stack_allocator::default_stacksize(), f1);
    CHECK( ctx);
	alloc.deallocate( sp, stack_allocator::default_stacksize() );
}

void test_start() {
    value1 = 0;
    stack_allocator alloc;
    void * sp = alloc.allocate( stack_allocator::default_stacksize() );
    ctx::fcontext_t ctx = ctx::make_fcontext( sp, stack_allocator::default_stacksize(), f1);
    CHECK( ctx);

    CHECK_EQUAL( 0, value1);
    ctx::jump_fcontext( ctx, 0);
    CHECK_EQUAL( 1, value1);
	alloc.deallocate( sp, stack_allocator::default_stacksize() );
}

void test_jump() {
    value1 = 0;
    stack_allocator alloc;
    void * sp = alloc.allocate( stack_allocator::default_stacksize() );
    ctx::fcontext_t ctx = ctx::make_fcontext( sp, stack_allocator::default_stacksize(), f3);
    CHECK( ctx);
    CHECK_EQUAL( 0, value1);
    ctx::transfer_t t = ctx::jump_fcontext( ctx, 0);
    CHECK_EQUAL( 1, value1);
    ctx::jump_fcontext( t.fctx, 0);
    CHECK_EQUAL( 2, value1);
	alloc.deallocate( sp, stack_allocator::default_stacksize() );
}

void test_result() {
    stack_allocator alloc;
    void * sp = alloc.allocate( stack_allocator::default_stacksize() );
    ctx::fcontext_t ctx = ctx::make_fcontext( sp, stack_allocator::default_stacksize(), f4);
    CHECK( ctx);
    ctx::transfer_t t = ctx::jump_fcontext( ctx, 0);
    int result = * ( int *) t.data;
    CHECK_EQUAL( 7, result);
	alloc.deallocate( sp, stack_allocator::default_stacksize() );
}

void test_arg() {
    stack_allocator alloc;
    int i = 7;
    void * sp = alloc.allocate( stack_allocator::default_stacksize() );
    ctx::fcontext_t ctx = ctx::make_fcontext( sp, stack_allocator::default_stacksize(), f5);
    CHECK( ctx);
    ctx::transfer_t t = ctx::jump_fcontext( ctx, & i);
    int result = * ( int *) t.data;
    CHECK_EQUAL( i, result);
	alloc.deallocate( sp, stack_allocator::default_stacksize() );
}

void test_transfer() {
    stack_allocator alloc;
    std::pair< int, int > data = std::make_pair( 3, 7);
    void * sp = alloc.allocate( stack_allocator::default_stacksize() );
    ctx::fcontext_t ctx = ctx::make_fcontext( sp, stack_allocator::default_stacksize(), f6);
    CHECK( ctx);
    ctx::transfer_t t = ctx::jump_fcontext( ctx, & data);
    int result = * ( int *) t.data;
    CHECK_EQUAL( 10, result);
    data = std::make_pair( 7, 7);
    t = ctx::jump_fcontext( t.fctx, & data);
    result = * ( int *) t.data;
    CHECK_EQUAL( 14, result);
	alloc.deallocate( sp, stack_allocator::default_stacksize() );
}

void test_exception() {
    stack_allocator alloc;
    std::string what("hello world");
    void * sp = alloc.allocate( stack_allocator::default_stacksize() );
    ctx::fcontext_t ctx = ctx::make_fcontext( sp, stack_allocator::default_stacksize(), f7);
    CHECK( ctx);
    ctx::jump_fcontext( ctx, & what);
    CHECK_EQUAL( std::string( what), value2);
	alloc.deallocate( sp, stack_allocator::default_stacksize() );
}

void test_fp() {
    stack_allocator alloc;
    double d = 7.13;
    void * sp = alloc.allocate( stack_allocator::default_stacksize() );
    ctx::fcontext_t ctx = ctx::make_fcontext( sp, stack_allocator::default_stacksize(), f8);
    CHECK( ctx);
    ctx::jump_fcontext( ctx, & d);
    CHECK_EQUAL( 10.58, value3);
	alloc.deallocate( sp, stack_allocator::default_stacksize() );
}

void test_stacked() {
    value1 = 0;
    stack_allocator alloc;
    void * sp = alloc.allocate( stack_allocator::default_stacksize());
    ctx::fcontext_t ctx = ctx::make_fcontext( sp, stack_allocator::default_stacksize(), f9);
    ctx::jump_fcontext( ctx, 0);
    CHECK_EQUAL( 3, value1);
	alloc.deallocate( sp, stack_allocator::default_stacksize() );
}

void test_ontop() {
    value1 = 0;
    value4 = 0;
    stack_allocator alloc;
    void * sp = alloc.allocate( stack_allocator::default_stacksize() );
    ctx::fcontext_t ctx = ctx::make_fcontext( sp, stack_allocator::default_stacksize(), f12);
    CHECK( ctx);
    ctx::transfer_t t = ctx::jump_fcontext( ctx, 0);
    CHECK_EQUAL( 0, value1);
    CHECK( 0 == value4);
    int i = -3;
    t = ctx::ontop_fcontext( t.fctx, & i, f11);
    CHECK_EQUAL( -3, value1);
    CHECK_EQUAL( & i, value4);
    CHECK_EQUAL( -3, * ( int *) t.data);
    CHECK_EQUAL( & i, ( int *) t.data);
	alloc.deallocate( sp, stack_allocator::default_stacksize() );
}

// ontop_fcontext() on a context that waits in jump_fcontext(): f15 runs on it and f12
// gets the transfer_t that f15 returns
void test_ontop_result() {
    value1 = 0;
    value4 = 0;
    stack_allocator alloc;
    void * sp = alloc.allocate( stack_allocator::default_stacksize() );
    ctx::fcontext_t ctx = ctx::make_fcontext( sp, stack_allocator::default_stacksize(), f12);
    ctx::transfer_t t = ctx::jump_fcontext( ctx, 0);
    int i = -3;
    t = ctx::ontop_fcontext( t.fctx, & i, f15);
    // f15 got the data passed to ontop_fcontext()
    CHECK_EQUAL( & i, value4);
    // f12 got the transfer_t returned by f15 and passed its data on
    CHECK_EQUAL( & value1, ( int *) t.data);
	alloc.deallocate( sp, stack_allocator::default_stacksize() );
}

// ontop_fcontext() on a context that has not run yet: the ontop-function runs on it,
// then the context-function is entered with the transfer_t the ontop-function returns.
// Returns a mask of the failed checks.
int ontop_fresh() {
    value1 = 0;
    value4 = 0;
    int failed = 0;
    stack_allocator alloc;
    void * sp = alloc.allocate( stack_allocator::default_stacksize() );
    ctx::fcontext_t ctx = ctx::make_fcontext( sp, stack_allocator::default_stacksize(), f16);
    int i = -3;
    ctx::transfer_t t = ctx::ontop_fcontext( ctx, & i, f15);
    // f15 got the data passed to ontop_fcontext()
    if ( & i != value4) {
        failed |= 1;
    }
    // f16 got the transfer_t returned by f15, not the one passed to f15
    if ( 1 != value1 || -3 != i) {
        failed |= 2;
    }
    // ontop_fcontext() returns what f16 passed to jump_fcontext()
    if ( & value1 != t.data) {
        failed |= 4;
    }
    // the context runs on
    t = ctx::jump_fcontext( t.fctx, & value1);
    if ( 11 != value1 || & value1 != t.data) {
        failed |= 8;
    }
	alloc.deallocate( sp, stack_allocator::default_stacksize() );
    return failed;
}

void test_ontop_fresh() {
#if defined(_WIN32)
    CHECK_EQUAL( 0, ontop_fresh() );
#else
    // A context that returns from the ontop-function to the code that ends the process
    // after the context-function returns would exit with status 0, so the checks run in
    // a child that exits with 0x40 | mask of the failed checks.
    pid_t pid = fork();
    CHECK( -1 != pid);
    if ( 0 == pid) {
        // a child that does not end is killed by SIGALRM, so the test fails instead of
        // hanging
        alarm( 30);
        _exit( 0x40 | ontop_fresh() );
    }
    int status = 0;
    CHECK_EQUAL( pid, waitpid( pid, & status, 0) );
    CHECK( WIFEXITED( status) );
    CHECK_EQUAL( 0x40, WEXITSTATUS( status) );
#endif
}

#if ! defined(_WIN32)
int return_fd = STDOUT_FILENO;
#endif

// Runs f18 on a context of its own and writes 'R' to return_fd (Windows: stdout) once f18
// has switched back. When f18 returns, the code that make_fcontext() sets up as its
// return address ends the process with exit status 0; otherwise this function returns.
int return_child() {
    stack_allocator alloc;
    void * sp = alloc.allocate( stack_allocator::default_stacksize() );
    ctx::fcontext_t ctx = ctx::make_fcontext( sp, stack_allocator::default_stacksize(), f18);
    int i = 7;
    ctx::transfer_t t = ctx::jump_fcontext( ctx, & i);
    if ( & i != t.data) {
        return 0x42;
    }
#if defined(_WIN32)
    if ( EOF == fputc( 'R', stdout) || 0 != fflush( stdout) ) {
        return 0x43;
    }
#else
    char const r = 'R';
    if ( 1 != ::write( return_fd, & r, 1) ) {
        return 0x43;
    }
#endif
    ctx::jump_fcontext( t.fctx, 0);
    return 0x41;
}

// A context-function that returns ends the process, so return_child() runs in a child
// process: forked, on Windows this program started again with the argument "return".
void test_return() {
#if defined(_WIN32)
    char * self = 0;
    CHECK_EQUAL( 0, _get_pgmptr( & self) );
    // cmd.exe /c removes the outer quotes
    std::string const cmd = std::string( "\"\"") + self + "\" return\"";
    FILE * p = _popen( cmd.c_str(), "r");
    CHECK( 0 != p);
    if ( 0 != p) {
        int const r = fgetc( p);
        CHECK_EQUAL( 'R', r);
        CHECK_EQUAL( 0, _pclose( p) );
    }
#else
    int fds[2] = { -1, -1 };
    CHECK_EQUAL( 0, ::pipe( fds) );
    pid_t pid = fork();
    CHECK( -1 != pid);
    if ( 0 == pid) {
        ::close( fds[0]);
        return_fd = fds[1];
        // a child that does not end is killed by SIGALRM
        alarm( 30);
        _exit( return_child() );
    }
    // without this copy of the write end, read() returns once the child has ended
    ::close( fds[1]);
    char r = 0;
    int const n = static_cast< int >( ::read( fds[0], & r, 1) );
    ::close( fds[0]);
    int status = 0;
    CHECK_EQUAL( pid, waitpid( pid, & status, 0) );
    // f18 switched back once, then its return ended the child with status 0
    CHECK_EQUAL( 1, n);
    CHECK_EQUAL( 'R', r);
    CHECK( WIFEXITED( status) );
    CHECK_EQUAL( 0, WEXITSTATUS( status) );
#endif
}

// make_fcontext() reserves the memory that the context-function may use in the frame of its
// caller below the top of the stack: the page above the top is inaccessible here.
void test_parameter_area() {
#if defined(_WIN32)
    SYSTEM_INFO si;
    ::GetSystemInfo( & si);
    std::size_t const page = si.dwPageSize;
#else
    std::size_t const page = static_cast< std::size_t >( ::sysconf( _SC_PAGESIZE) );
#endif
    std::size_t const size = 16 * page;
#if defined(_WIN32)
    char * base = static_cast< char * >(
        ::VirtualAlloc( 0, size + page, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE) );
    DWORD old;
    bool const guarded = 0 != base && ::VirtualProtect( base + size, page, PAGE_NOACCESS, & old);
#else
    char * base = static_cast< char * >(
        ::mmap( 0, size + page, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0) );
    bool const guarded = MAP_FAILED != base && 0 == ::mprotect( base + size, page, PROT_NONE);
#endif
    CHECK( guarded);
    if ( ! guarded) {
        return;
    }
    ctx::fcontext_t ctx = ctx::make_fcontext( base + size, size, f19);
    int i = 5;
    ctx::transfer_t t = ctx::jump_fcontext( ctx, & i);
    CHECK_EQUAL( & i, ( int *) t.data);
#if defined(_WIN32)
    ::VirtualFree( base, 0, MEM_RELEASE);
#else
    ::munmap( base, size + page);
#endif
}

void test_sscanf() {
    stack_allocator alloc;
    void * sp = alloc.allocate( stack_allocator::default_stacksize() );
    ctx::fcontext_t ctx = ctx::make_fcontext( sp, stack_allocator::default_stacksize(), f13);
    CHECK( ctx);
    ctx::jump_fcontext( ctx, 0);
	alloc.deallocate( sp, stack_allocator::default_stacksize() );
}

void test_snprintf() {
    stack_allocator alloc;
    void * sp = alloc.allocate( stack_allocator::default_stacksize() );
    ctx::fcontext_t ctx = ctx::make_fcontext( sp, stack_allocator::default_stacksize(), f14);
    ctx::jump_fcontext( ctx, 0);
	alloc.deallocate( sp, stack_allocator::default_stacksize() );
}

int main( int argc, char * argv[])
{
    // test_return() on Windows
    if ( 2 == argc && std::string( "return") == argv[1]) {
        return return_child();
    }
    test_setup();
    test_start();
    test_jump();
    test_result();
    test_arg();
    test_transfer();
    test_exception();
    test_fp();
    test_stacked();
    test_ontop();
    test_ontop_result();
    test_ontop_fresh();
    test_return();
    test_parameter_area();
    test_sscanf();
    test_snprintf();

    return test::report_errors();
}
