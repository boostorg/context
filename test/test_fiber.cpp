
//          Copyright Oliver Kowalke 2009.
// Distributed under the Boost Software License, Version 1.0.
//    (See accompanying file LICENSE_1_0.txt or copy at
//          http://www.boost.org/LICENSE_1_0.txt)

#include <stdio.h>
#include <stdlib.h>

#include <cassert>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <functional>
#include <memory>
#include <span>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>

#include "check.hpp"

#include <experimental/fiber_context>
#include <experimental/bits/fc_config.hpp>

#ifdef _WIN32
#include <windows.h>
#endif

namespace ctx = std::experimental;

int value1 = 0;
std::string value2;
double value3 = 0.;

struct X {
    ctx::fiber_context foo( ctx::fiber_context && f, int i) {
        value1 = i;
        return std::move( f);
    }
};

struct Y {
    Y() {
        value1 = 3;
    }

    Y( Y const&) = delete;
    Y & operator=( Y const&) = delete;

    ~Y() {
        value1 = 7;
    }
};

class moveable {
public:
    bool    state;
    int     value;

    moveable() :
        state( false),
        value( -1) {
    }

    moveable( int v) :
        state( true),
        value( v) {
    }

    moveable( moveable && other) :
        state( other.state),
        value( other.value) {
        other.state = false;
        other.value = -1;
    }

    moveable & operator=( moveable && other) {
        if ( this == & other) return * this;
        state = other.state;
        value = other.value;
        other.state = false;
        other.value = -1;
        return * this;
    }

    moveable( moveable const& other) = delete;
    moveable & operator=( moveable const& other) = delete;

    void operator()() {
        value1 = value;
    }
};

// a thrown object must be copyable, so the exception does not hold a fiber_context
struct my_exception : public std::runtime_error {
    using std::runtime_error::runtime_error;
};

void test_move() {
    value1 = 0;
    int i = 1;
    CHECK_EQUAL( 0, value1);
    ctx::fiber_context f1{
        [&i](ctx::fiber_context && f) {
            value1 = i;
            f = std::move( f).resume();
            value1 = i;
            return std::move( f);
        }};
    f1 = std::move( f1).resume();
    CHECK_EQUAL( 1, value1);
    CHECK( f1);
    ctx::fiber_context f2;
    CHECK( ! f2);
    f2 = std::move( f1);
    CHECK( ! f1);
    CHECK( f2);
    i = 3;
    f2 = std::move( f2).resume();
    CHECK_EQUAL( 3, value1);
    CHECK( ! f1);
    CHECK( ! f2);
}

void test_bind() {
    value1 = 0;
    X x;
    ctx::fiber_context f{ std::bind( & X::foo, x, std::placeholders::_1, 7) };
    f = std::move( f).resume();
    CHECK_EQUAL( 7, value1);
}

void test_exception() {
    {
        const char * what = "hello world";
        ctx::fiber_context f{
            [&what](ctx::fiber_context && f) {
                try {
                    throw std::runtime_error( what);
                } catch ( std::runtime_error const& e) {
                    value2 = e.what();
                }
                return std::move( f);
            }};
        f = std::move( f).resume();
        CHECK_EQUAL( std::string( what), value2);
        CHECK( ! f);
    }
}

void test_fp() {
    value3 = 0.;
    double d = 7.13;
    ctx::fiber_context f{
        [&d]( ctx::fiber_context && f) {
            d += 3.45;
            value3 = d;
            return std::move( f);
        }};
    f = std::move( f).resume();
    CHECK_EQUAL( 10.58, value3);
    CHECK( ! f);
}

void test_stacked() {
    value1 = 0;
    value3 = 0.;
    ctx::fiber_context f{
        [](ctx::fiber_context && f) {
            ctx::fiber_context f1{
                [](ctx::fiber_context && f) {
                    value1 = 3;
                    return std::move( f);
                }};
            f1 = std::move( f1).resume();
            value3 = 3.14;
            return std::move( f);
        }};
    f = std::move( f).resume();
    CHECK_EQUAL( 3, value1);
    CHECK_EQUAL( 3.14, value3);
    CHECK( ! f);
}

void test_stack_ctor() {
    value1 = 0;
    std::size_t const size = 128 * 1024;
    int i = 7;
    ctx::fiber_context f{
        [&i]( ctx::fiber_context && f) {
            value1 = i;
            return std::move( f);
        },
        std::span< std::byte >{ static_cast< std::byte * >( std::malloc( size) ), size },
        []( std::span< std::byte > stack) noexcept { std::free( stack.data() ); } };
    f = std::move( f).resume();
    CHECK_EQUAL( 7, value1);
    CHECK( ! f);
}

void test_ontop() {
    {
        int i = 3;
        bool stop = false;
        ctx::fiber_context f{ [&i,&stop](ctx::fiber_context && f) {
                    while ( ! stop) {
                        i *= 10;
                        f = std::move( f).resume();
                    }
                    return std::move( f);
                }};
        f = std::move( f).resume();
        // Pass fn by reference to see if the types are properly decayed.
        auto fn = [&i](ctx::fiber_context && f){
                   i -= 10;
                   return std::move( f);
        };
        f = std::move( f).resume_with(fn);
        CHECK( f);
        CHECK_EQUAL( i, 200);
        stop = true;
        f = std::move( f).resume();
        CHECK( ! f);
    }
    {
        ctx::fiber_context f1;
        ctx::fiber_context f{ [&f1](ctx::fiber_context && f) {
                    f = std::move( f).resume();
                    CHECK( ! f);
                    return std::move( f1);
                }};
        f = std::move( f).resume();
        f = std::move( f).resume_with(
               [&f1](ctx::fiber_context && f){
                   f1 = std::move( f);
                   return std::move( f);
               });
    }
}

struct move_only_ontop {
    std::unique_ptr< int >  p;
    int                 &   value;

    move_only_ontop( int v, int & value_) : p{ new int{ v } }, value( value_) {}
    move_only_ontop( move_only_ontop &&) = default;
    move_only_ontop( move_only_ontop const&) = delete;

    ctx::fiber_context operator()( ctx::fiber_context && f) {
        value = * p;
        return std::move( f);
    }
};

// a callable that can only be moved
void test_ontop_move_only() {
    int value = 0;
    ctx::fiber_context f{ [](ctx::fiber_context && f) {
                f = std::move( f).resume();
                return std::move( f);
            }};
    f = std::move( f).resume();
    CHECK( f);
    f = std::move( f).resume_with( move_only_ontop{ 7, value });
    CHECK( ! f);
    CHECK_EQUAL( value, 7);
}

void test_ontop_exception() {
    value1 = 0;
    value2 = "";
    int uncaught = -1;
    ctx::fiber_context back;
    // No loop around the try block: with the Microsoft C++ ABI Clang up to 23 can crash while
    // it compiles a loop that only an exception leaves
    // (https://github.com/llvm/llvm-project/pull/248114).
    ctx::fiber_context f{ [&uncaught,&back](ctx::fiber_context && f){
            value1 = 3;
            try {
                f = std::move( f).resume();
            } catch ( my_exception & ex) {
                value2 = ex.what();
                uncaught = std::uncaught_exceptions();
                return std::move( back);
            }
            return std::move( f);
    }};
    f = std::move( f).resume();
    CHECK_EQUAL( 3, value1);
    const char * what = "hello world";
    f = std::move( f).resume_with(
       [what,&back](ctx::fiber_context && f) -> ctx::fiber_context {
            back = std::move( f);
            throw my_exception( what);
       });
    CHECK( ! f);
    CHECK( ! back);
    CHECK_EQUAL( 3, value1);
    CHECK_EQUAL( std::string( what), value2);
    CHECK_EQUAL( 0, uncaught);
}

void test_termination1() {
    {
        value1 = 0;
        ctx::fiber_context f{
            [](ctx::fiber_context && f){
                Y y;
                f = std::move( f).resume();
                return std::move(f);
            }};
        f = std::move( f).resume();
        CHECK_EQUAL( 3, value1);
        f = std::move( f).resume();
        CHECK( ! f);
    }
    CHECK_EQUAL( 7, value1);
    {
        value1 = 0;
        CHECK_EQUAL( 0, value1);
        ctx::fiber_context f{
            [](ctx::fiber_context && f) {
                value1 = 3;
                return std::move( f);
            }};
        f = std::move( f).resume();
        CHECK_EQUAL( 3, value1);
        CHECK( ! f);
    }
    {
        value1 = 0;
        CHECK_EQUAL( 0, value1);
        int i = 3;
        ctx::fiber_context f{
            [&i](ctx::fiber_context && f){
                value1 = i;
                f = std::move( f).resume();
                value1 = i;
                return std::move( f);
            }};
        f = std::move( f).resume();
        CHECK( f);
        CHECK_EQUAL( i, value1);
        CHECK( f);
        i = 7;
        f = std::move( f).resume();
        CHECK( ! f);
        CHECK_EQUAL( i, value1);
    }
}

void test_termination2() {
    {
        value1 = 0;
        value3 = 0.0;
        ctx::fiber_context f{
            [](ctx::fiber_context && f){
                Y y;
                value1 = 3;
                value3 = 4.;
                f = std::move( f).resume();
                value1 = 7;
                value3 = 8.;
                f = std::move( f).resume();
                return std::move( f);
            }};
        CHECK_EQUAL( 0, value1);
        CHECK_EQUAL( 0., value3);
        f = std::move( f).resume();
        CHECK_EQUAL( 3, value1);
        CHECK_EQUAL( 4., value3);
        f = std::move( f).resume();
        f = std::move( f).resume();
        CHECK( ! f);
    }
    CHECK_EQUAL( 7, value1);
    CHECK_EQUAL( 8., value3);
}

void test_sscanf() {
    ctx::fiber_context{
		[]( ctx::fiber_context && f) {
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
			return std::move( f);
	}}.resume();
}

void test_snprintf() {
    ctx::fiber_context{
		[]( ctx::fiber_context && f) {
            {
                const char *fmt = "sqrt(2) = %f";
                char buf[19];
                snprintf( buf, sizeof( buf), fmt, std::sqrt( 2) );
                CHECK( 0 < sizeof( buf) );
                assert( std::string("sqrt(2) = 1.41") == std::string( buf, 14) );
            }
            {
                std::uint64_t n = 0xbcdef1234567890;
                const char *fmt = "0x%016llX";
                char buf[100];
                snprintf( buf, sizeof( buf), fmt, n);
                assert( std::string("0x0BCDEF1234567890") == std::string( buf, 18) );
            }
			return std::move( f);
	}}.resume();
}

#ifdef _WIN32
void test_bug12215() {
        ctx::fiber_context{
            [](ctx::fiber_context && f) {
                char buffer[MAX_PATH];
                GetModuleFileName( nullptr, buffer, MAX_PATH);
                return std::move( f);
            }}.resume();
}
#endif

// resumes a fiber in the destructor, while an exception unwinds the scope
struct count_and_resume {
    ctx::fiber_context  &   f;
    int                 &   count;

    ~count_and_resume() {
        count = std::uncaught_exceptions();
        f = std::move( f).resume();
    }
};

// with libstdc++ and libc++abi, each fiber has an exception state of its own: the fiber
// does not count the exception that unwinds the scope that resumed it
void test_uncaught_exceptions() {
    int in_fiber = 42;
    int in_main = 42;
    ctx::fiber_context f{
        [&in_fiber](ctx::fiber_context && m) {
            in_fiber = std::uncaught_exceptions();
            return std::move( m);
        }};
    try {
        count_and_resume r{ f, in_main };
        throw std::runtime_error( "unwinding");
    } catch ( std::runtime_error const&) {
    }
    CHECK( ! f);
    CHECK_EQUAL( in_main, 1);
#if defined(BOOST_CONTEXT_MANAGE_EXCEPTION_STATE)
    CHECK_EQUAL( in_fiber, 0);
#else
    CHECK_EQUAL( in_fiber, 1);
#endif
}

struct throwing_copy {
    throwing_copy() = default;
    throwing_copy( throwing_copy const&) {
        throw std::runtime_error("copy");
    }

    ctx::fiber_context operator()( ctx::fiber_context && f) {
        return std::move( f);
    }
};

// a deleter that counts its calls and records whether it was moved from
struct flag_deleter {
    int     *   calls;
    bool        moved_from{ false };

    explicit flag_deleter( int * calls_) :
        calls( calls_) {
    }

    flag_deleter( flag_deleter && other) noexcept :
        calls( other.calls) {
        other.moved_from = true;
    }

    void operator()( std::span< std::byte >) noexcept {
        ++ * calls;
    }
};

// the copy of the entry function throws: the constructors pass the exception on, the
// constructor with a stack leaves the stack and the deleter to the caller
void test_throwing_copy() {
    throwing_copy fn;
    bool thrown = false;
    try {
        ctx::fiber_context f{ fn };
    } catch ( std::runtime_error const&) {
        thrown = true;
    }
    CHECK( thrown);

    std::size_t const size = 64 * 1024;
    void * const stack = std::malloc( size);
    int calls = 0;
    flag_deleter d{ & calls };
    thrown = false;
    try {
        ctx::fiber_context f{ fn, std::span< std::byte >{ static_cast< std::byte * >( stack), size }, std::move( d) };
    } catch ( std::runtime_error const&) {
        thrown = true;
    }
    CHECK( thrown);
    CHECK_EQUAL( calls, 0);
    CHECK( ! d.moved_from);
    std::free( stack);
}

#if defined(BOOST_CONTEXT_MANAGE_EXCEPTION_STATE)
struct resume_in_destructor {
    ctx::fiber_context  &   f;

    ~resume_in_destructor() {
        f = std::move( f).resume();
    }
};

[[gnu::noinline]] void throw_int( ctx::fiber_context & f) {
    resume_in_destructor r{ f };
    throw 1;
}

[[gnu::noinline]] void throw_double( ctx::fiber_context & f) {
    resume_in_destructor r{ f };
    throw 1.5;
}

// two fibers are suspended in a destructor that runs while an exception unwinds them and
// are resumed in the order they were suspended in: each goes on with its own exception
void test_switch_in_cleanups() {
    bool a_caught = false, b_caught = false;
    ctx::fiber_context a{ [&a_caught](ctx::fiber_context && m) {
                try {
                    throw_int( m);
                } catch ( int) {
                    a_caught = true;
                } catch ( ...) {
                }
                return std::move( m);
            }};
    ctx::fiber_context b{ [&b_caught](ctx::fiber_context && m) {
                try {
                    throw_double( m);
                } catch ( double) {
                    b_caught = true;
                } catch ( ...) {
                }
                return std::move( m);
            }};
    a = std::move( a).resume();
    CHECK( a);
    b = std::move( b).resume();
    CHECK( b);
    CHECK_EQUAL( 0, std::uncaught_exceptions() );
    a = std::move( a).resume();
    CHECK( ! a);
    CHECK( a_caught);
    CHECK( ! b_caught);
    b = std::move( b).resume();
    CHECK( ! b);
    CHECK( b_caught);
}

#endif

#if defined(BOOST_USE_SEGMENTED_STACKS)
// the split-stack context of libgcc: the stack segments, the current segment and the
// guard that the prologue of a function compiled with -fsplit-stack compares the stack
// pointer with
struct split_stack {
    void    *   segments;
    void    *   current;
    void    *   guard;

    static split_stack get() {
        void * ss[ BOOST_CONTEXT_SEGMENTS];
        __splitstack_getcontext( ss);
        return { ss[ 0], ss[ 1], ss[ 3] };
    }

    // the first segment of a context that started without one is allocated when its
    // stack grows for the first time
    bool operator==( split_stack const& other) const {
        return current == other.current && guard == other.guard;
    }
};

char * volatile segmented_sink = nullptr;
int segmented_frames = 0;

struct segmented_frame {
    ~segmented_frame() {
        ++segmented_frames;
    }
};

// Every frame keeps 4 kB on the stack, so a recursion of 64 frames or more does not fit
// into the first segment of a fiber's segmented stack (128 kB) and continues on further
// segments. The sum is wrong if a frame was overwritten.
[[gnu::noinline]] int segmented_recursion( int n, std::function< void() > const& bottom) {
    segmented_frame frame;
    char buf[ 4 * 1024];
    std::memset( buf, n, sizeof( buf));
    segmented_sink = buf;
    const int sum = 0 < n ? segmented_recursion( n - 1, bottom) : ( bottom(), 0);
    for ( char c : buf) {
        if ( static_cast< char >( n) != c) {
            return -100000;
        }
    }
    return sum + n;
}

// a fiber runs in the split-stack context of its stack; suspended on a later segment
// it gets its split-stack context back when it is resumed, and so does the context
// that resumed it
void test_segmented_stack() {
    split_stack const main_state = split_stack::get();
    auto fn = []( int & sum, int n, split_stack const& main_state) {
        return [&sum,n,&main_state]( ctx::fiber_context && m) {
            // starts on the first segment of a segmented stack of its own, with its guard
            split_stack const start = split_stack::get();
            CHECK( start.segments != main_state.segments);
            CHECK( nullptr != start.guard);
            CHECK( start.guard != main_state.guard);
            sum = segmented_recursion( n, [&m,&start]{
                split_stack const state = split_stack::get();
                CHECK( state.segments == start.segments);
                CHECK( state.current != start.current);
                m = std::move( m).resume();
                CHECK( split_stack::get() == state);
                // grows on from the segment it was suspended on
                CHECK_EQUAL( segmented_recursion( 32, []{}), 32 * 33 / 2);
            });
            return std::move( m);
        };
    };
    int sum1 = 0;
    int sum2 = 0;
    ctx::fiber_context f1{ fn( sum1, 96, main_state) };
    ctx::fiber_context f2{ fn( sum2, 128, main_state) };
    f1 = std::move( f1).resume();
    CHECK( split_stack::get() == main_state);
    f2 = std::move( f2).resume();
    CHECK( split_stack::get() == main_state);
    f1 = std::move( f1).resume();
    f2 = std::move( f2).resume();
    CHECK( ! f1);
    CHECK( ! f2);
    CHECK_EQUAL( sum1, 96 * 97 / 2);
    CHECK_EQUAL( sum2, 128 * 129 / 2);
    CHECK( split_stack::get() == main_state);
}

// a function passed to resume_with() runs on top of the fiber in the split-stack
// context of the fiber and grows its stack
void test_segmented_stack_resume_with() {
    split_stack const main_state = split_stack::get();
    void * segments = nullptr;
    int sum = 0;
    ctx::fiber_context f{
        [&segments]( ctx::fiber_context && m) {
            segments = split_stack::get().segments;
            m = std::move( m).resume();
            return std::move( m);
        }};
    f = std::move( f).resume();
    f = std::move( f).resume_with( [&segments,&sum]( ctx::fiber_context && m) {
        CHECK( split_stack::get().segments == segments);
        sum = segmented_recursion( 64, []{});
        return std::move( m);
    });
    CHECK( ! f);
    CHECK( nullptr != segments);
    CHECK_EQUAL( sum, 64 * 65 / 2);
    CHECK( split_stack::get() == main_state);
}

// an exception crosses segments: 64 frames of 4 kB do not fit into the first segment
// (128 kB). Only on x86_64 and x32: on i386, s390x and ppc64 the unwinder can need more
// stack than libgcc keeps free below the lowest frame of a segment (doc/rationale.qbk), so
// the frames stay in the first segment there.
void test_segmented_stack_exception() {
#if defined(__x86_64__)
    int const depth = 64;
#else
    int const depth = 16;
#endif
    split_stack const main_state = split_stack::get();
    segmented_frames = 0;
    bool caught = false;
    ctx::fiber_context{
        [&caught]( ctx::fiber_context && m) {
            try {
                segmented_recursion( depth, []{ throw std::runtime_error( "bottom"); });
            } catch ( std::runtime_error const&) {
                caught = true;
            }
            return std::move( m);
        }}.resume();
    CHECK( caught);
    CHECK_EQUAL( segmented_frames, depth + 1);
    CHECK( split_stack::get() == main_state);
}

// a prepared fiber is resumed by another thread, which owns it then; suspended on a later
// segment of its stack it is finished by that thread
void test_segmented_stack_other_thread() {
    int sum = 0;
    ctx::fiber_context f{
        [&sum]( ctx::fiber_context && m) {
            sum = segmented_recursion( 64, [&m]{
                split_stack const state = split_stack::get();
                m = std::move( m).resume();
                CHECK( split_stack::get() == state);
                // grows on from the segment it was suspended on
                CHECK_EQUAL( segmented_recursion( 32, []{}), 32 * 33 / 2);
            });
            return std::move( m);
        }};
    std::thread t{ [&f]() {
        split_stack const thread_state = split_stack::get();
        f = std::move( f).resume();
        CHECK( split_stack::get() == thread_state);
        f = std::move( f).resume();
        CHECK( split_stack::get() == thread_state);
    }};
    t.join();
    CHECK( ! f);
    CHECK_EQUAL( sum, 64 * 65 / 2);
}

// a fiber on a stack passed to the constructor runs without the stack checks of
// -fsplit-stack: its stack does not grow
void test_segmented_stack_fixedsize() {
    split_stack const main_state = split_stack::get();
    int sentinel = 0;
    void * guard = & sentinel;
    std::size_t const size = 256 * 1024;
    ctx::fiber_context{
        [&guard]( ctx::fiber_context && m) {
            guard = split_stack::get().guard;
            return std::move( m);
        },
        std::span< std::byte >{ static_cast< std::byte * >( std::malloc( size) ), size },
        []( std::span< std::byte > stack) noexcept { std::free( stack.data() ); } }.resume();
    CHECK( nullptr == guard);
    CHECK( split_stack::get() == main_state);
}
#endif

int main()
{
    test_move();
    test_bind();
    test_exception();
    test_fp();
    test_stacked();
    test_stack_ctor();
    test_ontop();
    test_ontop_move_only();
    test_ontop_exception();
    test_termination1();
    test_termination2();
    test_sscanf();
    test_snprintf();
#ifdef _WIN32
    test_bug12215();
#endif
    test_uncaught_exceptions();
    test_throwing_copy();
#if defined(BOOST_CONTEXT_MANAGE_EXCEPTION_STATE)
    test_switch_in_cleanups();
#endif
#if defined(BOOST_USE_SEGMENTED_STACKS)
    test_segmented_stack();
    test_segmented_stack_resume_with();
    test_segmented_stack_exception();
    test_segmented_stack_other_thread();
    test_segmented_stack_fixedsize();
#endif

    return test::report_errors();
}
