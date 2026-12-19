
//          Copyright Oliver Kowalke 2009.
// Distributed under the Boost Software License, Version 1.0.
//    (See accompanying file LICENSE_1_0.txt or copy at
//          http://www.boost.org/LICENSE_1_0.txt)

#include <stdio.h>
#include <stdlib.h>

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <functional>
#include <iostream>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include <boost/array.hpp>
#include <boost/assert.hpp>
#include <boost/core/lightweight_test.hpp>
#include <boost/lexical_cast.hpp>
#include <boost/utility.hpp>
#include <boost/variant.hpp>

#include <boost/context/fiber.hpp>
#include <boost/context/detail/config.hpp>

#ifdef BOOST_WINDOWS
#include <windows.h>
#endif

#define BOOST_CHECK(x) BOOST_TEST(x)
#define BOOST_CHECK_EQUAL(a, b) BOOST_TEST_EQ(a, b)

#if defined(BOOST_MSVC)
# pragma warning(push)
# pragma warning(disable: 4702 4723 4996)
#endif

typedef boost::variant<int,std::string> variant_t;

namespace ctx = boost::context;

int value1 = 0;
std::string value2;
double value3 = 0.;

struct X {
    ctx::fiber foo( ctx::fiber && f, int i) {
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

struct my_exception : public std::runtime_error {
    ctx::fiber   f;
    my_exception( ctx::fiber && f_, char const* what) :
        std::runtime_error( what),
        f{ std::move( f_) } {
    }
};

#ifdef BOOST_MSVC
// Optimizations can remove the integer-divide-by-zero here.
#pragma optimize("", off)
void seh( bool & catched) {
    __try {
        int i = 1;
        i /= 0;
    } __except( EXCEPTION_EXECUTE_HANDLER) {
        catched = true;
    }
}
#pragma optimize("", on)
#endif

void test_move() {
    value1 = 0;
    int i = 1;
    BOOST_CHECK_EQUAL( 0, value1);
    ctx::fiber f1{
        [&i](ctx::fiber && f) {
            value1 = i;
            f = std::move( f).resume();
            value1 = i;
            return std::move( f);
        }};
    f1 = std::move( f1).resume();
    BOOST_CHECK_EQUAL( 1, value1);
    BOOST_CHECK( f1);
    ctx::fiber f2;
    BOOST_CHECK( ! f2);
    f2 = std::move( f1);
    BOOST_CHECK( ! f1);
    BOOST_CHECK( f2);
    i = 3;
    f2 = std::move( f2).resume();
    BOOST_CHECK_EQUAL( 3, value1);
    BOOST_CHECK( ! f1);
    BOOST_CHECK( ! f2);
}

void test_bind() {
    value1 = 0;
    X x;
    ctx::fiber f{ std::bind( & X::foo, x, std::placeholders::_1, 7) };
    f = std::move( f).resume();
    BOOST_CHECK_EQUAL( 7, value1);
}

void test_exception() {
    {
        const char * what = "hello world";
        ctx::fiber f{
            [&what](ctx::fiber && f) {
                try {
                    throw std::runtime_error( what);
                } catch ( std::runtime_error const& e) {
                    value2 = e.what();
                }
                return std::move( f);
            }};
        f = std::move( f).resume();
        BOOST_CHECK_EQUAL( std::string( what), value2);
        BOOST_CHECK( ! f);
    }
#ifdef BOOST_MSVC
    {
        bool catched = false;
        std::thread([&catched](){
                ctx::fiber f{ [&catched](ctx::fiber && f){
                            seh( catched);
                            return std::move( f);
                        }};
            BOOST_CHECK( f);
            f = std::move( f).resume();
        }).join();
        BOOST_CHECK( catched);
    }
#endif
}

void test_fp() {
    value3 = 0.;
    double d = 7.13;
    ctx::fiber f{
        [&d]( ctx::fiber && f) {
            d += 3.45;
            value3 = d;
            return std::move( f);
        }};
    f = std::move( f).resume();
    BOOST_CHECK_EQUAL( 10.58, value3);
    BOOST_CHECK( ! f);
}

void test_stacked() {
    value1 = 0;
    value3 = 0.;
    ctx::fiber f{
        [](ctx::fiber && f) {
            ctx::fiber f1{
                [](ctx::fiber && f) {
                    value1 = 3;
                    return std::move( f);
                }};
            f1 = std::move( f1).resume();
            value3 = 3.14;
            return std::move( f);
        }};
    f = std::move( f).resume();
    BOOST_CHECK_EQUAL( 3, value1);
    BOOST_CHECK_EQUAL( 3.14, value3);
    BOOST_CHECK( ! f);
}

void test_prealloc() {
    value1 = 0;
    ctx::default_stack alloc;
    ctx::stack_context sctx( alloc.allocate() );
    void * sp = static_cast< char * >( sctx.sp) - 10;
    std::size_t size = sctx.size - 10;
    int i = 7;
    ctx::fiber f{
        std::allocator_arg, ctx::preallocated( sp, size, sctx), alloc,
        [&i]( ctx::fiber && f) {
            value1 = i;
            return std::move( f);
        }};
    f = std::move( f).resume();
    BOOST_CHECK_EQUAL( 7, value1);
    BOOST_CHECK( ! f);
}

void test_ontop() {
    {
        int i = 3;
        ctx::fiber f{ [&i](ctx::fiber && f) {
                    for (;;) {
                        i *= 10;
                        f = std::move( f).resume();
                    }
                    return std::move( f);
                }};
        f = std::move( f).resume();
        // Pass fn by reference to see if the types are properly decayed.
        auto fn = [&i](ctx::fiber && f){
                   i -= 10;
                   return std::move( f);
        };
        f = std::move( f).resume_with(fn);
        BOOST_CHECK( f);
        BOOST_CHECK_EQUAL( i, 200);
    }
    {
        ctx::fiber f1;
        ctx::fiber f{ [&f1](ctx::fiber && f) {
                    f = std::move( f).resume();
                    BOOST_CHECK( ! f);
                    return std::move( f1);
                }};
        f = std::move( f).resume();
        f = std::move( f).resume_with(
               [&f1](ctx::fiber && f){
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

    ctx::fiber operator()( ctx::fiber && f) {
        value = * p;
        return std::move( f);
    }
};

// a callable that can only be moved
void test_ontop_move_only() {
    int value = 0;
    ctx::fiber f{ [](ctx::fiber && f) {
                f = std::move( f).resume();
                return std::move( f);
            }};
    f = std::move( f).resume();
    BOOST_CHECK( f);
    f = std::move( f).resume_with( move_only_ontop{ 7, value });
    BOOST_CHECK( ! f);
    BOOST_CHECK_EQUAL( value, 7);
}

void test_compare() {
    auto fn = [](ctx::fiber && f) { return std::move( f); };
    ctx::fiber e1, e2;
    BOOST_CHECK( e1 == e2);
    BOOST_CHECK( ! ( e1 != e2) );
    BOOST_CHECK( ! ( e1 < e2) );
    BOOST_CHECK( ! ( e1 > e2) );
    BOOST_CHECK( e1 <= e2);
    BOOST_CHECK( e1 >= e2);
    ctx::fiber f1{ fn }, f2{ fn };
    BOOST_CHECK( f1 == f1);
    BOOST_CHECK( f1 != f2);
    BOOST_CHECK( ! ( f1 == f2) );
    BOOST_CHECK( f1 != e1);
    BOOST_CHECK( ( f1 < f2) != ( f2 < f1) );
    BOOST_CHECK( ( f1 < f2) == ( f2 > f1) );
    BOOST_CHECK( ( f1 <= f2) == ! ( f2 < f1) );
    BOOST_CHECK( ( f1 >= f2) == ! ( f1 < f2) );
    BOOST_CHECK( f1 <= f1);
    BOOST_CHECK( f1 >= f1);
}

void test_ontop_exception() {
    value1 = 0;
    value2 = "";
    int uncaught = -1;
    ctx::fiber f{ [&uncaught](ctx::fiber && f){
            for (;;) {
                value1 = 3;
                try {
                    f = std::move( f).resume();
                } catch ( my_exception & ex) {
                    value2 = ex.what();
                    uncaught = std::uncaught_exceptions();
                    return std::move( ex.f);
                }
            }
            return std::move( f);
    }};
    f = std::move( f).resume();
    BOOST_CHECK_EQUAL( 3, value1);
    const char * what = "hello world";
    f = std::move( f).resume_with(
       [what](ctx::fiber && f){
            throw my_exception( std::move( f), what);
            return std::move( f);
       });
    BOOST_CHECK_EQUAL( 3, value1);
    BOOST_CHECK_EQUAL( std::string( what), value2);
    BOOST_CHECK_EQUAL( 0, uncaught);
}

void test_termination1() {
    {
        value1 = 0;
        ctx::fiber f{
            [](ctx::fiber && f){
                Y y;
                f = std::move( f).resume();
                return std::move(f);
            }};
        f = std::move( f).resume();
        BOOST_CHECK_EQUAL( 3, value1);
    }
    BOOST_CHECK_EQUAL( 7, value1);
    {
        value1 = 0;
        BOOST_CHECK_EQUAL( 0, value1);
        ctx::fiber f{
            [](ctx::fiber && f) {
                value1 = 3;
                return std::move( f);
            }};
        f = std::move( f).resume();
        BOOST_CHECK_EQUAL( 3, value1);
        BOOST_CHECK( ! f);
    }
    {
        value1 = 0;
        BOOST_CHECK_EQUAL( 0, value1);
        int i = 3;
        ctx::fiber f{
            [&i](ctx::fiber && f){
                value1 = i;
                f = std::move( f).resume();
                value1 = i;
                return std::move( f);
            }};
        f = std::move( f).resume();
        BOOST_CHECK( f);
        BOOST_CHECK_EQUAL( i, value1);
        BOOST_CHECK( f);
        i = 7;
        f = std::move( f).resume();
        BOOST_CHECK( ! f);
        BOOST_CHECK_EQUAL( i, value1);
    }
}

void test_termination2() {
    {
        value1 = 0;
        value3 = 0.0;
        ctx::fiber f{
            [](ctx::fiber && f){
                Y y;
                value1 = 3;
                value3 = 4.;
                f = std::move( f).resume();
                value1 = 7;
                value3 = 8.;
                f = std::move( f).resume();
                return std::move( f);
            }};
        BOOST_CHECK_EQUAL( 0, value1);
        BOOST_CHECK_EQUAL( 0., value3);
        f = std::move( f).resume();
        BOOST_CHECK_EQUAL( 3, value1);
        BOOST_CHECK_EQUAL( 4., value3);
        f = std::move( f).resume();
    }
    BOOST_CHECK_EQUAL( 7, value1);
    BOOST_CHECK_EQUAL( 8., value3);
}

void test_sscanf() {
    ctx::fiber{
		[]( ctx::fiber && f) {
			{
				double n1 = 0;
				double n2 = 0;
				sscanf("3.14 7.13", "%lf %lf", & n1, & n2);
				BOOST_CHECK( n1 == 3.14);
				BOOST_CHECK( n2 == 7.13);
			}
			{
				int n1=0;
				int n2=0;
				sscanf("1 23", "%d %d", & n1, & n2);
				BOOST_CHECK( n1 == 1);
				BOOST_CHECK( n2 == 23);
			}
			{
				int n1=0;
				int n2=0;
				sscanf("1 jjj 23", "%d %*[j] %d", & n1, & n2);
				BOOST_CHECK( n1 == 1);
				BOOST_CHECK( n2 == 23);
			}
			return std::move( f);
	}}.resume();
}

void test_snprintf() {
    ctx::fiber{
		[]( ctx::fiber && f) {
            {
                const char *fmt = "sqrt(2) = %f";
                char buf[19];
                snprintf( buf, sizeof( buf), fmt, std::sqrt( 2) );
                BOOST_CHECK( 0 < sizeof( buf) );
                BOOST_ASSERT( std::string("sqrt(2) = 1.41") == std::string( buf, 14) );
            }
            {
                std::uint64_t n = 0xbcdef1234567890;
                const char *fmt = "0x%016llX";
                char buf[100];
                snprintf( buf, sizeof( buf), fmt, n);
                BOOST_ASSERT( std::string("0x0BCDEF1234567890") == std::string( buf, 18) );
            }
			return std::move( f);
	}}.resume();
}

#ifdef BOOST_WINDOWS
void test_bug12215() {
        ctx::fiber{
            [](ctx::fiber && f) {
                char buffer[MAX_PATH];
                GetModuleFileName( nullptr, buffer, MAX_PATH);
                return std::move( f);
            }}.resume();
}
#endif

void test_goodcatch() {
    value1 = 0;
    value3 = 0.0;
    {
        ctx::fiber f{
            []( ctx::fiber && f) {
                Y y;
                value3 = 2.;
                f = std::move( f).resume();
                try {
                    value3 = 3.;
                    f = std::move( f).resume();
                } catch ( boost::context::detail::forced_unwind const&) {
                    value3 = 4.;
                    throw;
                } catch (...) {
                    value3 = 5.;
                }
                value3 = 6.;
                return std::move( f);
            }};
        BOOST_CHECK_EQUAL( 0, value1);
        BOOST_CHECK_EQUAL( 0., value3);
        f = std::move( f).resume();
        BOOST_CHECK_EQUAL( 3, value1);
        BOOST_CHECK_EQUAL( 2., value3);
        f = std::move( f).resume();
        BOOST_CHECK_EQUAL( 3, value1);
        BOOST_CHECK_EQUAL( 3., value3);
    }
    BOOST_CHECK_EQUAL( 7, value1);
    BOOST_CHECK_EQUAL( 4., value3);
}

void test_badcatch() {
#if 0
    value1 = 0;
    value3 = 0.;
    {
        ctx::fiber f{
            []( ctx::fiber && f) {
                Y y;
                try {
                    value3 = 3.;
                    f = std::move( f).resume();
                } catch (...) {
                    value3 = 5.;
                }
                return std::move( f);
            }};
        BOOST_CHECK_EQUAL( 0, value1);
        BOOST_CHECK_EQUAL( 0., value3);
        f = std::move( f).resume();
        BOOST_CHECK_EQUAL( 3, value1);
        BOOST_CHECK_EQUAL( 3., value3);
        // the destruction of ctx here will cause a forced_unwind to be thrown that is not caught
        // in fn19.  That will trigger the "not caught" assertion in ~forced_unwind.  Getting that
        // assertion to propagate back here cleanly is non-trivial, and there seems to not be a good
        // way to hook directly into the assertion when it happens on an alternate stack.
        std::move( f);
    }
    BOOST_CHECK_EQUAL( 7, value1);
    BOOST_CHECK_EQUAL( 4., value3);
#endif
}

void test_uncaught_exceptions() {
    int i = 42;
    {
        ctx::fiber f{
            [&i](ctx::fiber && f ) {
                struct scope_test {
                    int &i_;
                    scope_test( int &i) :
                        i_(i) {
                    }
                    ~scope_test() {
                        i_ = std::uncaught_exceptions();
                    }
                };
                scope_test scope( i);
                return std::move( f).resume();
        }};
        f = std::move(f).resume();
    }
    BOOST_CHECK_EQUAL( i, 1);
}

static int stacks_allocated = 0;
static int stacks_deallocated = 0;

struct counting_stack {
    ctx::fixedsize_stack    salloc;

    ctx::stack_context allocate() {
        ++stacks_allocated;
        return salloc.allocate();
    }

    void deallocate( ctx::stack_context & sctx) noexcept {
        ++stacks_deallocated;
        salloc.deallocate( sctx);
    }
};

struct throwing_copy {
    throwing_copy() = default;
    throwing_copy( throwing_copy const&) {
        throw std::runtime_error("copy");
    }

    ctx::fiber operator()( ctx::fiber && f) {
        return std::move( f);
    }
};

// the copy of the context-function throws: the constructor passes the exception on and
// gives the stack back
void test_throwing_copy() {
    stacks_allocated = stacks_deallocated = 0;
    counting_stack salloc;
    throwing_copy fn;
    bool thrown = false;
    try {
        ctx::fiber f{ std::allocator_arg, salloc, fn };
    } catch ( std::runtime_error const&) {
        thrown = true;
    }
    BOOST_CHECK( thrown);
    BOOST_CHECK_EQUAL( stacks_allocated, 1);
    BOOST_CHECK_EQUAL( stacks_deallocated, 1);

    thrown = false;
    try {
        ctx::stack_context sctx = salloc.allocate();
        ctx::fiber f{ std::allocator_arg, ctx::preallocated( sctx.sp, sctx.size, sctx), salloc, fn };
    } catch ( std::runtime_error const&) {
        thrown = true;
    }
    BOOST_CHECK( thrown);
    BOOST_CHECK_EQUAL( stacks_allocated, 2);
    BOOST_CHECK_EQUAL( stacks_deallocated, 2);
}

#if defined(BOOST_CONTEXT_MANAGE_EXCEPTION_STATE)
struct resume_in_destructor {
    ctx::fiber  &   f;

    ~resume_in_destructor() {
        f = std::move( f).resume();
    }
};

BOOST_NOINLINE void throw_int( ctx::fiber & f) {
    resume_in_destructor r{ f };
    throw 1;
}

BOOST_NOINLINE void throw_double( ctx::fiber & f) {
    resume_in_destructor r{ f };
    throw 1.5;
}

// two fibers are suspended in a destructor that runs while an exception unwinds them and
// are resumed in the order they were suspended in: each goes on with its own exception
void test_switch_in_cleanups() {
    bool a_caught = false, b_caught = false;
    ctx::fiber a{ [&a_caught](ctx::fiber && m) {
                try {
                    throw_int( m);
                } catch ( int) {
                    a_caught = true;
                } catch ( ...) {
                }
                return std::move( m);
            }};
    ctx::fiber b{ [&b_caught](ctx::fiber && m) {
                try {
                    throw_double( m);
                } catch ( double) {
                    b_caught = true;
                } catch ( ...) {
                }
                return std::move( m);
            }};
    a = std::move( a).resume();
    BOOST_CHECK( a);
    b = std::move( b).resume();
    BOOST_CHECK( b);
    BOOST_CHECK_EQUAL( 0, std::uncaught_exceptions() );
    a = std::move( a).resume();
    BOOST_CHECK( ! a);
    BOOST_CHECK( a_caught);
    BOOST_CHECK( ! b_caught);
    b = std::move( b).resume();
    BOOST_CHECK( ! b);
    BOOST_CHECK( b_caught);
}

// with libstdc++ and libc++abi, each fiber has an exception state of its own
void test_uncaught_exceptions_unwinding() {
    struct scope_test {
        int &i_;
        scope_test( int &i) :
            i_(i) {
        }
        ~scope_test() {
            i_ = std::uncaught_exceptions();
        }
    };
    int i = 42;
    int j = 42;
    try {
        scope_test outer( j);
        ctx::fiber f{
            [&i](ctx::fiber && f ) {
                scope_test scope( i);
                return std::move( f).resume();
        }};
        f = std::move(f).resume();
        // ~fiber() unwinds the fiber while this exception is in flight
        throw std::runtime_error("unwinding");
    } catch ( std::runtime_error const&) {
    }
    // the fiber counts only its forced_unwind
    BOOST_CHECK_EQUAL( i, 1);
    // the runtime_error is counted again after the fiber is destroyed
    BOOST_CHECK_EQUAL( j, 1);
}

// a fiber that switches while an exception unwinds it takes its exception state along
// when another thread resumes it
void test_uncaught_exceptions_other_thread() {
    struct suspend_test {
        ctx::fiber &f_;
        int &before_;
        int &after_;
        suspend_test( ctx::fiber &f, int &before, int &after) :
            f_(f), before_(before), after_(after) {
        }
        ~suspend_test() {
            before_ = std::uncaught_exceptions();
            f_ = std::move( f_).resume();
            after_ = std::uncaught_exceptions();
        }
    };
    int before = 42;
    int after = 42;
    int in_thread = 42;
    bool caught = false;
    ctx::fiber f{
        [&before,&after,&caught](ctx::fiber && f ) {
            try {
                suspend_test suspend( f, before, after);
                throw std::runtime_error("unwinding");
            } catch ( std::runtime_error const&) {
                caught = true;
            }
            return std::move( f);
    }};
    f = std::move(f).resume();
    // the exception that unwinds the suspended fiber is not counted in this thread
    BOOST_CHECK_EQUAL( std::uncaught_exceptions(), 0);
    std::thread t{ [&f,&in_thread]() {
        f = std::move(f).resume();
        in_thread = std::uncaught_exceptions();
    }};
    t.join();
    BOOST_CHECK( ! f);
    BOOST_CHECK_EQUAL( before, 1);
    // counted in the exception state of the thread that resumed the fiber
    BOOST_CHECK_EQUAL( after, 1);
    BOOST_CHECK( caught);
    BOOST_CHECK_EQUAL( in_thread, 0);
    BOOST_CHECK_EQUAL( std::uncaught_exceptions(), 0);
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

// Every frame keeps 4 kB on the stack, so on a segmented stack that starts with 16 kB
// the recursion continues on further segments. The sum is wrong if a frame was
// overwritten.
BOOST_NOINLINE int segmented_recursion( int n, std::function< void() > const& bottom) {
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
    auto fn = []( int & sum, int n, ctx::stack_context const& sctx) {
        return [&sum,n,&sctx]( ctx::fiber && m) {
            // starts on the first segment of its stack, with its guard
            split_stack const start = split_stack::get();
            BOOST_CHECK( start.segments == sctx.segments_ctx[ 0]);
            BOOST_CHECK( start.guard == sctx.segments_ctx[ 3]);
            sum = segmented_recursion( n, [&m,&sctx]{
                split_stack const state = split_stack::get();
                BOOST_CHECK( state.segments == sctx.segments_ctx[ 0]);
                BOOST_CHECK( state.current != sctx.segments_ctx[ 0]);
                m = std::move( m).resume();
                BOOST_CHECK( split_stack::get() == state);
                // grows on from the segment it was suspended on
                BOOST_CHECK_EQUAL( segmented_recursion( 32, []{}), 32 * 33 / 2);
            });
            return std::move( m);
        };
    };
    ctx::segmented_stack salloc( 16 * 1024);
    ctx::stack_context sctx1 = salloc.allocate();
    ctx::stack_context sctx2 = salloc.allocate();
    int sum1 = 0;
    int sum2 = 0;
    ctx::fiber f1{ std::allocator_arg, ctx::preallocated( sctx1.sp, sctx1.size, sctx1), salloc,
                   fn( sum1, 64, sctx1) };
    ctx::fiber f2{ std::allocator_arg, ctx::preallocated( sctx2.sp, sctx2.size, sctx2), salloc,
                   fn( sum2, 96, sctx2) };
    f1 = std::move( f1).resume();
    BOOST_CHECK( split_stack::get() == main_state);
    f2 = std::move( f2).resume();
    BOOST_CHECK( split_stack::get() == main_state);
    f1 = std::move( f1).resume();
    f2 = std::move( f2).resume();
    BOOST_CHECK( ! f1);
    BOOST_CHECK( ! f2);
    BOOST_CHECK_EQUAL( sum1, 64 * 65 / 2);
    BOOST_CHECK_EQUAL( sum2, 96 * 97 / 2);
    BOOST_CHECK( split_stack::get() == main_state);
}

// a function passed to resume_with() runs on top of the fiber in the split-stack
// context of the fiber and grows its stack
void test_segmented_stack_resume_with() {
    split_stack const main_state = split_stack::get();
    void * segments = nullptr;
    int sum = 0;
    ctx::fiber f{ std::allocator_arg, ctx::segmented_stack( 16 * 1024),
        [&segments]( ctx::fiber && m) {
            segments = split_stack::get().segments;
            m = std::move( m).resume();
            return std::move( m);
        }};
    f = std::move( f).resume();
    f = std::move( f).resume_with( [&segments,&sum]( ctx::fiber && m) {
        BOOST_CHECK( split_stack::get().segments == segments);
        sum = segmented_recursion( 64, []{});
        return std::move( m);
    });
    BOOST_CHECK( ! f);
    BOOST_CHECK( nullptr != segments);
    BOOST_CHECK_EQUAL( sum, 64 * 65 / 2);
    BOOST_CHECK( split_stack::get() == main_state);
}

// a fiber suspended on a later segment of its stack is unwound, and an exception
// crosses segments
void test_segmented_stack_unwind() {
    split_stack const main_state = split_stack::get();
    segmented_frames = 0;
    {
        ctx::fiber f{ std::allocator_arg, ctx::segmented_stack( 16 * 1024),
            []( ctx::fiber && m) {
                segmented_recursion( 64, [&m]{ m = std::move( m).resume(); });
                return std::move( m);
            }};
        f = std::move( f).resume();
        BOOST_CHECK( f);
    }
    BOOST_CHECK_EQUAL( segmented_frames, 65);
    BOOST_CHECK( split_stack::get() == main_state);
    segmented_frames = 0;
    bool caught = false;
    ctx::fiber{ std::allocator_arg, ctx::segmented_stack( 16 * 1024),
        [&caught]( ctx::fiber && m) {
            try {
                segmented_recursion( 64, []{ throw std::runtime_error( "bottom"); });
            } catch ( std::runtime_error const&) {
                caught = true;
            }
            return std::move( m);
        }}.resume();
    BOOST_CHECK( caught);
    BOOST_CHECK_EQUAL( segmented_frames, 65);
    BOOST_CHECK( split_stack::get() == main_state);
}

// a fiber suspended on a later segment of its stack is finished by another thread
void test_segmented_stack_other_thread() {
    int sum = 0;
    ctx::fiber f{ std::allocator_arg, ctx::segmented_stack( 16 * 1024),
        [&sum]( ctx::fiber && m) {
            sum = segmented_recursion( 64, [&m]{
                split_stack const state = split_stack::get();
                m = std::move( m).resume();
                BOOST_CHECK( split_stack::get() == state);
                // resumed by the other thread, grows on in that thread
                BOOST_CHECK_EQUAL( segmented_recursion( 32, []{}), 32 * 33 / 2);
            });
            return std::move( m);
        }};
    f = std::move( f).resume();
    std::thread t{ [&f]() {
        split_stack const thread_state = split_stack::get();
        f = std::move( f).resume();
        BOOST_CHECK( split_stack::get() == thread_state);
    }};
    t.join();
    BOOST_CHECK( ! f);
    BOOST_CHECK_EQUAL( sum, 64 * 65 / 2);
}

// a fiber with another stack allocator runs without the stack checks of -fsplit-stack:
// its stack does not grow
void test_segmented_stack_fixedsize() {
    split_stack const main_state = split_stack::get();
    int sentinel = 0;
    void * guard = & sentinel;
    ctx::fiber{ std::allocator_arg, ctx::fixedsize_stack(),
        [&guard]( ctx::fiber && m) {
            guard = split_stack::get().guard;
            return std::move( m);
        }}.resume();
    BOOST_CHECK( nullptr == guard);
    BOOST_CHECK( split_stack::get() == main_state);
}
#endif

int main()
{
    test_move();
    test_bind();
    test_exception();
    test_fp();
    test_stacked();
    test_prealloc();
    test_ontop();
    test_ontop_move_only();
    test_compare();
    test_ontop_exception();
    test_termination1();
    test_termination2();
    test_sscanf();
    test_snprintf();
#ifdef BOOST_WINDOWS
    test_bug12215();
#endif
    test_goodcatch();
    test_badcatch();
    test_uncaught_exceptions();
    test_throwing_copy();
#if defined(BOOST_CONTEXT_MANAGE_EXCEPTION_STATE)
    test_switch_in_cleanups();
    test_uncaught_exceptions_unwinding();
    test_uncaught_exceptions_other_thread();
#endif
#if defined(BOOST_USE_SEGMENTED_STACKS)
    test_segmented_stack();
    test_segmented_stack_resume_with();
    test_segmented_stack_unwind();
    test_segmented_stack_other_thread();
    test_segmented_stack_fixedsize();
#endif

    return boost::report_errors();
}

#if defined(BOOST_MSVC)
# pragma warning(pop)
#endif
