
//          Copyright Oliver Kowalke 2026.
// Distributed under the Boost Software License, Version 1.0.
//    (See accompanying file LICENSE_1_0.txt or copy at
//          http://www.boost.org/LICENSE_1_0.txt)

// std::experimental::fiber_context against P0876R24 [fiber.context]

#include <array>
#include <cfenv>
#include <cstddef>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <functional>
#include <latch>
#include <memory>
#include <new>
#include <span>
#include <sstream>
#include <stdexcept>
#include <string>
#include <thread>
#include <type_traits>
#include <utility>
#include <vector>

#include "check.hpp"

#include <experimental/fiber_context>

#if defined(__linux__)
# include <cstdio>
# include <unistd.h>
#endif

namespace ctx = std::experimental;

// C1: the members of [fiber.context.class]

using entry_pointer = ctx::fiber_context (*)( ctx::fiber_context &&);
using deleter_pointer = void (*)( std::span< std::byte >);

template< typename T >
concept resumable_lvalue = requires ( T & t) { t.resume(); };

static_assert( std::is_nothrow_default_constructible_v< ctx::fiber_context >);
static_assert( ! std::is_copy_constructible_v< ctx::fiber_context >);
static_assert( ! std::is_copy_assignable_v< ctx::fiber_context >);
static_assert( ! std::is_constructible_v< ctx::fiber_context, ctx::fiber_context & >);
static_assert( std::is_nothrow_move_constructible_v< ctx::fiber_context >);
static_assert( std::is_nothrow_move_assignable_v< ctx::fiber_context >);
static_assert( std::is_nothrow_swappable_v< ctx::fiber_context >);
// explicit fiber_context( F && entry)
static_assert( std::is_constructible_v< ctx::fiber_context, entry_pointer >);
static_assert( ! std::is_convertible_v< entry_pointer, ctx::fiber_context >);
static_assert( std::is_constructible_v< ctx::fiber_context, entry_pointer, std::span< std::byte >, deleter_pointer >);
// explicit operator bool
static_assert( ! std::is_convertible_v< ctx::fiber_context, bool >);
// resume() && and resume_with() &&
static_assert( std::is_same_v< decltype( std::declval< ctx::fiber_context >().resume() ), ctx::fiber_context >);
static_assert( std::is_same_v< decltype( std::declval< ctx::fiber_context >().resume_with( std::identity{}) ),
                               ctx::fiber_context >);
static_assert( ! resumable_lvalue< ctx::fiber_context >);
static_assert( noexcept( std::declval< ctx::fiber_context const& >().can_resume() ) );
static_assert( noexcept( std::declval< ctx::fiber_context const& >().empty() ) );
static_assert( noexcept( static_cast< bool >( std::declval< ctx::fiber_context const& >() ) ) );
static_assert( noexcept( std::declval< ctx::fiber_context & >().swap( std::declval< ctx::fiber_context & >() ) ) );
// the state is one pointer
static_assert( sizeof( ctx::fiber_context) == sizeof( void *) );

#if defined(BOOST_CONTEXT_FORCED_UNWIND)
// unwind( fiber_context &&): not a member, takes an rvalue only and returns nothing
template< typename T >
concept unwindable = requires ( T && t) { ctx::unwind( std::forward< T >( t) ); };

static_assert( unwindable< ctx::fiber_context >);
static_assert( ! unwindable< ctx::fiber_context & >);
static_assert( std::is_void_v< decltype( ctx::unwind( std::declval< ctx::fiber_context >() ) ) >);
#endif

std::string trace;

ctx::fiber_context topfunc( ctx::fiber_context && caller) {
    trace += "topfunc ";
    return std::move( caller);
}

ctx::fiber_context injected( ctx::fiber_context && caller) {
    trace += "injected ";
    return std::move( caller);
}

// C2: an empty and a prepared fiber_context
void test_empty() {
    ctx::fiber_context e;
    CHECK( e.empty() );
    CHECK( ! e);
    CHECK( ! e.can_resume() );
    ctx::fiber_context f{ topfunc };
    CHECK( ! f.empty() );
    CHECK( f);
    CHECK( f.can_resume() );
    f = std::move( f).resume();
    CHECK( f.empty() );
}

// C3: move construction and move assignment empty the source, swap exchanges the states
void test_move_swap() {
    ctx::fiber_context f{ topfunc };
    ctx::fiber_context g{ std::move( f) };
    CHECK( f.empty() );
    CHECK( ! g.empty() );
    ctx::fiber_context h;
    h = std::move( g);
    CHECK( g.empty() );
    CHECK( ! h.empty() );
    h = std::move( h).resume();
    CHECK( h.empty() );

    std::string out;
    ctx::fiber_context a{ [&out]( ctx::fiber_context && caller) {
        out += "a";
        return std::move( caller);
    }};
    ctx::fiber_context b{ [&out]( ctx::fiber_context && caller) {
        out += "b";
        return std::move( caller);
    }};
    a.swap( b);
    a = std::move( a).resume();
    CHECK_EQUAL( out, std::string{ "b" });
    CHECK( a.empty() );
    swap( a, b);
    CHECK( ! a.empty() );
    CHECK( b.empty() );
    a = std::move( a).resume();
    CHECK_EQUAL( out, std::string{ "ba" });
    CHECK( a.empty() );
}

// C4: the entry function runs when the fiber is resumed the first time and receives the
// fiber that resumed it; resume() empties *this
void test_entry() {
    int i = 0;
    bool caller_empty = true;
    bool self_empty = false;
    ctx::fiber_context f;
    f = ctx::fiber_context{ [&]( ctx::fiber_context && caller) {
        caller_empty = caller.empty();
        // no fiber_context represents the running fiber
        self_empty = f.empty();
        i = 1;
        caller = std::move( caller).resume();
        i = 2;
        return std::move( caller);
    }};
    CHECK_EQUAL( 0, i);
    f = std::move( f).resume();
    CHECK_EQUAL( 1, i);
    CHECK( ! caller_empty);
    CHECK( self_empty);
    CHECK( ! f.empty() );
    f = std::move( f).resume();
    CHECK_EQUAL( 2, i);
    CHECK( f.empty() );
}

// C5: a fiber that terminates by returning a fiber other than its caller resumes it, and
// the successor receives an empty fiber_context (P0876, terminating_fiber_complex)
void test_successor() {
    std::string out;
    ctx::fiber_context m;
    bool f1_parameter_empty = false;
    ctx::fiber_context f1{ [&]( ctx::fiber_context && f) {
        out += "f1 ";
        f1_parameter_empty = f.empty();
        return std::move( m);
    }};
    ctx::fiber_context f2{ [&]( ctx::fiber_context && f) {
        out += "f2 ";
        m = std::move( f);
        return std::move( f1);
    }};
    ctx::fiber_context r = std::move( f2).resume();
    out += "main";
    CHECK( r.empty() );
    CHECK( f1_parameter_empty);
    CHECK_EQUAL( out, std::string{ "f2 f1 main" });
}

// C6: resume_with() injects a function into a suspended fiber (P0876, inject function into
// suspended fiber)
void test_resume_with() {
    std::ostringstream os;
    int data = 0;
    ctx::fiber_context f{ [&]( ctx::fiber_context && m) {
        os << "f1: entered first time: " << data << "\n";
        data += 1;
        m = std::move( m).resume();
        os << "f1: entered second time: " << data << "\n";
        data += 1;
        m = std::move( m).resume();
        os << "f1: entered third time: " << data << "\n";
        return std::move( m);
    }};
    f = std::move( f).resume();
    os << "f1: returned first time: " << data << "\n";
    data += 1;
    f = std::move( f).resume();
    os << "f1: returned second time: " << data << "\n";
    data += 1;
    f = std::move( f).resume_with( [&]( ctx::fiber_context && m) {
        os << "f2: entered: " << data << "\n";
        data = -1;
        return std::move( m);
    });
    os << "f1: returned third time\n";
    CHECK( f.empty() );
    CHECK_EQUAL( os.str(), std::string{
            "f1: entered first time: 0\n"
            "f1: returned first time: 1\n"
            "f1: entered second time: 2\n"
            "f1: returned second time: 3\n"
            "f2: entered: 4\n"
            "f1: entered third time: -1\n"
            "f1: returned third time\n" });
}

struct non_movable {
    int &   calls;

    explicit non_movable( int & calls_) :
        calls( calls_) {
    }

    non_movable( non_movable const&) = delete;
    non_movable( non_movable &&) = delete;

    ctx::fiber_context operator()( ctx::fiber_context && caller) {
        ++calls;
        return std::move( caller);
    }
};

struct move_only {
    std::unique_ptr< int >  p;
    int                 &   value;
    int                 &   moves;

    move_only( int v, int & value_, int & moves_) :
        p{ new int{ v } },
        value( value_),
        moves( moves_) {
    }

    move_only( move_only && other) noexcept :
        p{ std::move( other.p) },
        value( other.value),
        moves( other.moves) {
        ++moves;
    }

    ctx::fiber_context operator()( ctx::fiber_context && caller) {
        value = * p;
        return std::move( caller);
    }
};

// C7: resume_with() invokes std::forward< Fn >( fn) itself: neither copied nor moved
void test_resume_with_callables() {
    ctx::fiber_context f{ []( ctx::fiber_context && caller) {
        for ( int i = 0; i < 5; ++i) {
            caller = std::move( caller).resume();
        }
        return std::move( caller);
    }};
    f = std::move( f).resume();
    // a function object that can not be moved, passed as lvalue
    int calls = 0;
    non_movable nm{ calls };
    f = std::move( f).resume_with( nm);
    CHECK_EQUAL( 1, calls);
    // a move-only function object, passed as rvalue
    int value = 0;
    int moves = 0;
    f = std::move( f).resume_with( move_only{ 7, value, moves });
    CHECK_EQUAL( 7, value);
    CHECK_EQUAL( 0, moves);
    // a function
    trace.clear();
    f = std::move( f).resume_with( injected);
    CHECK_EQUAL( trace, std::string{ "injected " });
    // resume() is equivalent to resume_with( identity() )
    f = std::move( f).resume_with( std::identity{});
    CHECK( ! f.empty() );
    f = std::move( f).resume();
    CHECK( f.empty() );
}

// C8: resume_with() on a prepared fiber: the result of the function is passed to the entry
// function (P0876, initial_resume_with)
void test_initial_resume_with() {
    trace.clear();
    ctx::fiber_context f( topfunc);
    ctx::fiber_context r = std::move( f).resume_with( injected);
    CHECK( r.empty() );
    CHECK_EQUAL( trace, std::string{ "injected topfunc " });

    // the function returns an empty fiber_context: the entry function receives it
    bool parameter_empty = false;
    ctx::fiber_context m;
    ctx::fiber_context g{ [&]( ctx::fiber_context && caller) {
        parameter_empty = caller.empty();
        return std::move( m);
    }};
    r = std::move( g).resume_with( [&m]( ctx::fiber_context && caller) {
        m = std::move( caller);
        return ctx::fiber_context{};
    });
    CHECK( parameter_empty);
    CHECK( r.empty() );
}

// A thrown object must be copyable ([except.throw]), so an exception can not hold a
// fiber_context: the function that throws leaves its caller in a variable.
struct my_exception : public std::runtime_error {
    using std::runtime_error::runtime_error;
};

// C9: an exception thrown by the function passed to resume_with() is thrown by the call of
// resume() that the resumed fiber is suspended in
void test_resume_with_exception() {
    std::string what;
    ctx::fiber_context back;
    ctx::fiber_context f{ [&what, &back]( ctx::fiber_context && caller) {
        try {
            caller = std::move( caller).resume();
        } catch ( my_exception & ex) {
            what = ex.what();
            return std::move( back);
        }
        return std::move( caller);
    }};
    f = std::move( f).resume();
    f = std::move( f).resume_with( [&back]( ctx::fiber_context && caller) -> ctx::fiber_context {
        back = std::move( caller);
        throw my_exception{ "abc" };
    });
    CHECK( f.empty() );
    CHECK( back.empty() );
    CHECK_EQUAL( what, std::string{ "abc" });
}

// thrown only to unwind a fiber
struct unwind_fiber {};

// logs its destruction and the number of uncaught exceptions at that point
struct unwind_probe {
    std::string &   log;
    int             frame;

    ~unwind_probe() {
        log += "~" + std::to_string( frame) + ":" + std::to_string( std::uncaught_exceptions() ) + " ";
    }
};

// frame n calls frame n - 1; frame 1 rethrows what it catches, frame 0 suspends the fiber
[[gnu::noinline]] void unwind_frames( int n, ctx::fiber_context & caller, std::string & log) {
    unwind_probe const probe{ log, n };
    if ( 0 == n) {
        caller = std::move( caller).resume();
        log += "resumed ";
    } else if ( 1 == n) {
        try {
            unwind_frames( n - 1, caller, log);
        } catch ( ...) {
            log += "rethrow ";
            throw;
        }
    } else {
        unwind_frames( n - 1, caller, log);
    }
}

// C17: a suspended fiber is unwound explicitly (destroying its fiber_context calls
// std::terminate): resume_with() with a function that throws on the stack of the fiber. The
// exception destroys the objects of the frames of the fiber, innermost first, also through
// a handler that rethrows it; the entry function catches it and returns the fiber that threw
// it, so the fiber ends and its stack is released.
void test_unwind_suspended() {
    std::size_t const size = 64 * 1024;
    std::span< std::byte > const stack{ static_cast< std::byte * >( std::malloc( size) ), size };
    int calls = 0;
    std::string log;
    ctx::fiber_context back;
    ctx::fiber_context f{
        [&log, &back]( ctx::fiber_context && caller) -> ctx::fiber_context {
            try {
                unwind_frames( 2, caller, log);
            } catch ( unwind_fiber const&) {
                log += "caught:" + std::to_string( std::uncaught_exceptions() );
                return std::move( back);
            }
            return std::move( caller);
        },
        stack,
        [&calls]( std::span< std::byte > s) noexcept {
            ++calls;
            std::free( s.data() );
        }};
    f = std::move( f).resume();
    CHECK( ! f.empty() );
    CHECK( log.empty() );
    // instead of destroying f
    f = std::move( f).resume_with( [&back]( ctx::fiber_context && caller) -> ctx::fiber_context {
        back = std::move( caller);
        throw unwind_fiber{};
    });
    CHECK( f.empty() );
    CHECK( back.empty() );
    CHECK_EQUAL( log, std::string{ "~0:1 rethrow ~1:1 ~2:1 caught:0" });
    CHECK_EQUAL( 1, calls);
    CHECK_EQUAL( 0, std::uncaught_exceptions() );
}

// C10: resume_with() may be reentered: a function running on top of one fiber resumes
// another fiber with a function of its own; the function may return a third fiber
void test_reentrant_resume_with() {
    {
        std::string out;
        ctx::fiber_context b{ [&out]( ctx::fiber_context && m) {
            out += "b1 ";
            m = std::move( m).resume();
            out += "b2 ";
            return std::move( m);
        }};
        ctx::fiber_context c{ [&out]( ctx::fiber_context && m) {
            out += "c1 ";
            m = std::move( m).resume();
            out += "c2 ";
            return std::move( m);
        }};
        b = std::move( b).resume();
        c = std::move( c).resume();
        CHECK_EQUAL( out, std::string{ "b1 c1 " });
        b = std::move( b).resume_with( [&]( ctx::fiber_context && m) {
            out += "fn-b ";
            c = std::move( c).resume_with( [&out]( ctx::fiber_context && n) {
                out += "fn-c ";
                return std::move( n);
            });
            // c terminated and resumed b, on top of which this function still runs
            CHECK( c.empty() );
            out += "fn-b-end ";
            return std::move( m);
        });
        CHECK( b.empty() );
        CHECK_EQUAL( out, std::string{ "b1 c1 fn-b fn-c c2 fn-b-end b2 " });
    }
    {
        std::string out;
        ctx::fiber_context main_fiber;
        ctx::fiber_context d{ [&]( ctx::fiber_context && m) {
            // m is e, which the function passed to resume_with() returned
            out += m.empty() ? "d:empty " : "d:fiber ";
            m = std::move( m).resume();
            out += "d2 ";
            CHECK( m.empty() );
            return std::move( main_fiber);
        }};
        ctx::fiber_context e{ [&out]( ctx::fiber_context && m) {
            out += "e1 ";
            return std::move( m);
        }};
        ctx::fiber_context r = std::move( d).resume_with( [&]( ctx::fiber_context && m) {
            main_fiber = std::move( m);
            return std::move( e);
        });
        CHECK( r.empty() );
        CHECK_EQUAL( out, std::string{ "d:fiber e1 d2 " });
    }
}

int deleter_calls = 0;
int entry_destroyed_before_deleter = 0;

// an entry function that records whether it was destroyed before the deleter ran
struct tracked_entry {
    bool    owner{ true };

    tracked_entry() = default;

    tracked_entry( tracked_entry && other) noexcept :
        owner( std::exchange( other.owner, false) ) {
    }

    ~tracked_entry() {
        if ( owner) {
            entry_destroyed_before_deleter = 0 == deleter_calls ? 1 : -1;
        }
    }

    ctx::fiber_context operator()( ctx::fiber_context && caller) {
        return std::move( caller);
    }
};

// C11: the stack constructor; the deleter is invoked once with the stack, after entry_copy
// was destroyed; a stack that is too short throws std::length_error
void test_stack_ctor() {
    std::size_t const size = 64 * 1024;
    std::span< std::byte > const stack{ static_cast< std::byte * >( std::malloc( size) ), size };
    deleter_calls = 0;
    entry_destroyed_before_deleter = 0;
    std::span< std::byte > passed;
    {
        ctx::fiber_context f{ tracked_entry{}, stack, [&passed]( std::span< std::byte > s) noexcept {
            ++deleter_calls;
            passed = s;
            std::free( s.data() );
        }};
        CHECK_EQUAL( 0, deleter_calls);
        CHECK( f.can_resume() );
        f = std::move( f).resume();
        CHECK( f.empty() );
    }
    CHECK_EQUAL( 1, deleter_calls);
    CHECK_EQUAL( 1, entry_destroyed_before_deleter);
    CHECK( passed.data() == stack.data() );
    CHECK_EQUAL( passed.size(), stack.size() );

    std::span< std::byte > const short_stack{ static_cast< std::byte * >( std::malloc( size) ), size };
    int calls = 0;
    bool length_error = false;
    try {
        ctx::fiber_context f{ topfunc, short_stack.first( 64), [&calls]( std::span< std::byte >) noexcept {
            ++calls;
        }};
        f = std::move( f).resume();
    } catch ( std::length_error const&) {
        length_error = true;
    }
    CHECK( length_error);
    CHECK_EQUAL( 0, calls);
    std::free( short_stack.data() );
}

// an entry function of N bytes; the fiber reads the last byte of its copy
template< std::size_t N >
struct sized_entry {
    std::array< std::byte, N >  data{};
    int                     *   last;

    explicit sized_entry( int * last_) noexcept :
        last( last_) {
    }

    ctx::fiber_context operator()( ctx::fiber_context && caller) {
        * last = std::to_integer< int >( data.back() );
        return std::move( caller);
    }
};

// C15: the constructor without a stack throws std::bad_alloc if entry_copy does not fit on
// the default stack (128 KiB); an entry function of 64 KiB fits
void test_default_stack_length() {
    int last = 0;
    {
        auto const entry = std::make_unique< sized_entry< 64 * 1024 > >( & last);
        entry->data.back() = std::byte{ 42 };
        ctx::fiber_context f{ * entry };
        f = std::move( f).resume();
        CHECK( f.empty() );
    }
    CHECK_EQUAL( 42, last);

    bool bad_alloc = false;
    try {
        auto const entry = std::make_unique< sized_entry< 256 * 1024 > >( & last);
        ctx::fiber_context f{ * entry };
        f = std::move( f).resume();
    } catch ( std::bad_alloc const&) {
        bad_alloc = true;
    }
    CHECK( bad_alloc);
}

#if defined(__linux__)
// size of the address space of the process in bytes; 0 if it can not be read
std::size_t address_space() {
    std::size_t pages = 0;
    if ( std::FILE * const f = std::fopen( "/proc/self/statm", "r") ) {
        if ( 1 != std::fscanf( f, "%zu", & pages) ) {
            pages = 0;
        }
        std::fclose( f);
    }
    return pages * static_cast< std::size_t >( ::sysconf( _SC_PAGESIZE) );
}

char * volatile frame_sink = nullptr;

// Every frame keeps 4 KiB on the stack. Returns the number of frames that were not
// overwritten: n + 1.
[[gnu::noinline]] int frames( int n) {
    char buf[ 4 * 1024];
    std::memset( buf, n, sizeof( buf) );
    frame_sink = buf;
    int const below = 0 < n ? frames( n - 1) : 0;
    frame_sink = nullptr;
    char const c = static_cast< char >( n);
    return below + ( c == buf[ 0] && c == buf[ sizeof( buf) - 1] ? 1 : 0);
}

// C16: the stack that the constructor without a stack allocates is released when the
// fiber ends, a segmented stack with all its segments: the address space does not grow
// with the number of fibers that ended (2048 stacks that are not released take 256 MiB)
void test_default_stack_release() {
    auto const run = [] {
        ctx::fiber_context f{ []( ctx::fiber_context && caller) {
#if defined(BOOST_USE_SEGMENTED_STACKS)
            // 256 KiB: the stack grows beyond its first segment
            CHECK_EQUAL( 65, frames( 64) );
#else
            CHECK_EQUAL( 17, frames( 16) );
#endif
            return std::move( caller);
        }};
        f = std::move( f).resume();
        CHECK( f.empty() );
    };
    run();
    std::size_t const before = address_space();
    CHECK( 0 != before);
    for ( int i = 0; i < 2048; ++i) {
        run();
    }
    CHECK( address_space() < before + 64 * 1024 * 1024);
}
#endif

#if defined(BOOST_CONTEXT_FORCED_UNWIND)
// logs the destruction of an object in a frame of a fiber that is unwound
struct unwound {
    std::string &   log;
    char const *    name;

    ~unwound() {
        log += '~';
        log += name;
        log += ' ';
    }
};

// the exception state that the first destructor sees while unwind() unwinds a fiber
struct unwind_state {
    int     uncaught{ -1 };
    bool    current{ true };
};

// logs like unwound and records the exception state
struct unwound_first {
    std::string &   log;
    unwind_state &  state;

    ~unwound_first() {
        state.uncaught = std::uncaught_exceptions();
        state.current = static_cast< bool >( std::current_exception() );
        log += "~c ";
    }
};

// suspends the fiber
[[gnu::noinline]] void forced_c( ctx::fiber_context & caller, std::string & log, unwind_state & state) {
    unwound_first const c{ log, state };
    caller = std::move( caller).resume();
    log += "c ";
}

// a handler that rethrows what it catches
[[gnu::noinline]] void forced_b( ctx::fiber_context & caller, std::string & log, unwind_state & state) {
    unwound const b{ log, "b" };
    try {
        forced_c( caller, log, state);
    } catch ( ...) {
        log += "rethrow ";
        throw;
    }
    log += "b ";
}

// a handler for a type
[[gnu::noinline]] void forced_a( ctx::fiber_context & caller, std::string & log, unwind_state & state) {
    unwound const a{ log, "a" };
    try {
        forced_b( caller, log, state);
    } catch ( std::exception const&) {
        log += "exception ";
    }
    log += "a ";
}

// an entry function that counts the destructions of its copies
struct counted_entry {
    int *           destroyed;
    std::string *   log;
    unwind_state *  state;

    ~counted_entry() {
        ++ * destroyed;
    }

    ctx::fiber_context operator()( ctx::fiber_context && caller) {
        unwound const e{ * log, "e" };
        forced_a( caller, * log, * state);
        * log += "e ";
        return std::move( caller);
    }
};

// C18: unwind() ends a suspended fiber. It destroys the objects in the frames of the fiber,
// innermost first, without an exception: no handler for a type is entered, catch ( ...) is
// and may rethrow, and the innermost destructor sees neither an uncaught exception nor a
// current one. Then entry_copy is destroyed and the stack released: a stack passed to the
// constructor is handed to its deleter, the default stack (fixed-size or segmented) is freed.
void test_forced_unwind() {
    {
        std::size_t const size = 64 * 1024;
        std::span< std::byte > const stack{ static_cast< std::byte * >( std::malloc( size) ), size };
        int destroyed = 0;
        int calls = 0;
        int destroyed_before_release = -1;
        std::string log;
        unwind_state state;
        ctx::fiber_context f{
            counted_entry{ & destroyed, & log, & state },
            stack,
            [&]( std::span< std::byte > s) noexcept {
                ++calls;
                destroyed_before_release = destroyed;
                std::free( s.data() );
            }};
        f = std::move( f).resume();
        CHECK( ! f.empty() );
        CHECK( log.empty() );
        // the temporary entry function
        CHECK_EQUAL( 1, destroyed);
        ctx::unwind( std::move( f) );
        CHECK( f.empty() );
        CHECK_EQUAL( log, std::string{ "~c rethrow ~b ~a ~e " });
        CHECK_EQUAL( 0, state.uncaught);
        CHECK( ! state.current);
        CHECK_EQUAL( 2, destroyed);
        CHECK_EQUAL( 2, destroyed_before_release);
        CHECK_EQUAL( 1, calls);
        CHECK_EQUAL( 0, std::uncaught_exceptions() );
        CHECK( ! std::current_exception() );
    }
    {
        int destroyed = 0;
        std::string log;
        unwind_state state;
        ctx::fiber_context f{ counted_entry{ & destroyed, & log, & state } };
        f = std::move( f).resume();
        CHECK( ! f.empty() );
        CHECK_EQUAL( 1, destroyed);
        ctx::unwind( std::move( f) );
        CHECK( f.empty() );
        CHECK_EQUAL( log, std::string{ "~c rethrow ~b ~a ~e " });
        CHECK_EQUAL( 0, state.uncaught);
        CHECK( ! state.current);
        CHECK_EQUAL( 2, destroyed);
        CHECK_EQUAL( 0, std::uncaught_exceptions() );
    }
}

// C19: unwind() ends a prepared fiber: the entry function is not called, entry_copy is
// destroyed and the stack released
void test_forced_unwind_prepared() {
    std::size_t const size = 64 * 1024;
    std::span< std::byte > const stack{ static_cast< std::byte * >( std::malloc( size) ), size };
    int destroyed = 0;
    int calls = 0;
    std::string log;
    unwind_state state;
    ctx::fiber_context f{
        counted_entry{ & destroyed, & log, & state },
        stack,
        [&calls]( std::span< std::byte > s) noexcept {
            ++calls;
            std::free( s.data() );
        }};
    CHECK_EQUAL( 1, destroyed);
    ctx::unwind( std::move( f) );
    CHECK( f.empty() );
    CHECK_EQUAL( 2, destroyed);
    CHECK_EQUAL( 1, calls);

    ctx::fiber_context g{ counted_entry{ & destroyed, & log, & state } };
    CHECK_EQUAL( 3, destroyed);
    ctx::unwind( std::move( g) );
    CHECK( g.empty() );
    CHECK_EQUAL( 4, destroyed);
    CHECK( log.empty() );
}

[[gnu::noinline]] void swallow_inner( ctx::fiber_context & caller, std::string & log) {
    unwound const i{ log, "i" };
    caller = std::move( caller).resume();
    log += "i ";
}

// a handler that ends without rethrowing; it has no exception that it could store
[[gnu::noinline]] void swallow_first( ctx::fiber_context & caller, std::string & log) {
    unwound const s{ log, "s" };
    try {
        swallow_inner( caller, log);
    } catch ( ...) {
        log += std::current_exception() ? "exception " : "caught ";
    }
    log += "s ";
}

// a handler that is left with return
[[gnu::noinline]] int swallow_second( ctx::fiber_context & caller, std::string & log) {
    unwound const t{ log, "t" };
    try {
        swallow_first( caller, log);
    } catch ( ...) {
        log += "caught ";
        return 1;
    }
    log += "t ";
    return 0;
}

// C20: a handler that catches the unwinding and ends without rethrowing it does not let the
// fiber go on: the unwinding continues behind the handler, the code after it is not executed.
// std::current_exception() is empty in the handler.
void test_forced_unwind_swallow() {
    std::string log;
    ctx::fiber_context f{ [&log]( ctx::fiber_context && caller) {
        unwound const e{ log, "e" };
        if ( 0 != swallow_second( caller, log) ) {
            log += "returned ";
        }
        log += "e ";
        return std::move( caller);
    }};
    f = std::move( f).resume();
    CHECK( log.empty() );
    ctx::unwind( std::move( f) );
    CHECK( f.empty() );
    CHECK_EQUAL( log, std::string{ "~i caught ~s caught ~t ~e " });
    CHECK_EQUAL( 0, std::uncaught_exceptions() );
}

// checks that the frames of a fiber are unwound innermost first, and counts them
struct deep_frame {
    int &   count;
    bool &  ordered;
    int     n;

    ~deep_frame() {
        ordered = ordered && n == count;
        ++count;
    }
};

// Frame n calls frame n - 1, frame 0 suspends the fiber. Every frame keeps 4 KiB on the
// stack. Every 16th frame catches the unwinding and ends the handler, the frames halfway in
// between rethrow it.
[[gnu::noinline]] int deep_frames( int n, ctx::fiber_context & caller, int & count, bool & ordered, int & handlers) {
    char buf[ 4 * 1024];
    std::memset( buf, n, sizeof( buf) );
    // the compiler has to keep the whole buffer on the stack
    __asm__ __volatile__( "" : : "r"( buf) : "memory");
    deep_frame const frame{ count, ordered, n };
    if ( 0 == n) {
        caller = std::move( caller).resume();
        return buf[ 0];
    }
    if ( 0 == n % 16) {
        try {
            return deep_frames( n - 1, caller, count, ordered, handlers) + buf[ 0];
        } catch ( ...) {
            ++handlers;
        }
        return -1;
    }
    if ( 8 == n % 16) {
        try {
            return deep_frames( n - 1, caller, count, ordered, handlers) + buf[ 0];
        } catch ( ...) {
            ++handlers;
            throw;
        }
    }
    return deep_frames( n - 1, caller, count, ordered, handlers) + buf[ 0];
}

// C21: unwind() on a deep stack. With BOOST_USE_SEGMENTED_STACKS the frames are in many
// stack segments (256 KiB, the first segment has 128 KiB): the unwinding passes from segment
// to segment, also where a handler rethrows it or ends. Only on x86_64, x32 and s390x: on i386
// and ppc64 the unwinder can need more stack than libgcc keeps free below the lowest frame of
// a segment (doc/rationale.qbk), so the frames stay in the first segment there. The stack is
// released with all its segments: the address space does not grow with the number of fibers
// that were unwound (512 fixed-size stacks that are not released take 64 MiB).
void test_forced_unwind_deep() {
    auto const run = [] {
#if defined(BOOST_USE_SEGMENTED_STACKS) && ( defined(__x86_64__) || defined(__s390x__) )
        int const depth = 64;
#else
        int const depth = 16;
#endif
        int count = 0;
        bool ordered = true;
        int handlers = 0;
        ctx::fiber_context f{ [&]( ctx::fiber_context && caller) {
            deep_frames( depth, caller, count, ordered, handlers);
            return std::move( caller);
        }};
        f = std::move( f).resume();
        CHECK( ! f.empty() );
        CHECK_EQUAL( 0, count);
        ctx::unwind( std::move( f) );
        CHECK( f.empty() );
        CHECK_EQUAL( depth + 1, count);
        CHECK( ordered);
        CHECK_EQUAL( depth / 8, handlers);
    };
    run();
#if defined(__linux__)
    std::size_t const before = address_space();
    CHECK( 0 != before);
    for ( int i = 0; i < 512; ++i) {
        run();
    }
    CHECK( address_space() < before + 32 * 1024 * 1024);
#endif
}

// unwinds the fiber it holds when it is destroyed
struct unwinding_owner {
    ctx::fiber_context  f;
    std::string &       log;

    ~unwinding_owner() {
        log += "~owner( ";
        ctx::unwind( std::move( f) );
        log += ") ";
    }
};

// C22: a destructor that runs while a fiber is unwound unwinds another fiber
void test_forced_unwind_nested() {
    std::string log;
    ctx::fiber_context outer{ [&log]( ctx::fiber_context && caller) {
        ctx::fiber_context inner{ [&log]( ctx::fiber_context && c) {
            unwound const i{ log, "inner" };
            c = std::move( c).resume();
            return std::move( c);
        }};
        inner = std::move( inner).resume();
        unwinding_owner const owner{ std::move( inner), log };
        unwound const o{ log, "outer" };
        caller = std::move( caller).resume();
        return std::move( caller);
    }};
    outer = std::move( outer).resume();
    CHECK( log.empty() );
    ctx::unwind( std::move( outer) );
    CHECK( outer.empty() );
    CHECK_EQUAL( log, std::string{ "~outer ~owner( ~inner ) " });
    CHECK_EQUAL( 0, std::uncaught_exceptions() );
}

// an exception that logs its destruction
struct handled {
    std::string *   log;
    char const *    name;

    handled( std::string * log_, char const * name_) :
        log( log_), name( name_) {
    }

    handled( handled const&) = default;

    ~handled() {
        * log += '~';
        * log += name;
        * log += ' ';
    }
};

// C23: a fiber that waits in a handler is unwound: the exception it handles is destroyed.
// The fiber that unwinds it keeps its own exception state.
void test_forced_unwind_handler() {
    std::string log;
    ctx::fiber_context f{ [&log]( ctx::fiber_context && caller) {
        try {
            throw handled{ & log, "fiber" };
        } catch ( handled const&) {
            caller = std::move( caller).resume();
            log += "resumed ";
        }
        return std::move( caller);
    }};
    f = std::move( f).resume();
    try {
        throw handled{ & log, "main" };
    } catch ( handled const& ex) {
        ctx::unwind( std::move( f) );
        CHECK( f.empty() );
        CHECK( static_cast< bool >( std::current_exception() ) );
        CHECK_EQUAL( std::string{ ex.name }, std::string{ "main" });
        log += "unwound ";
    }
    CHECK_EQUAL( log, std::string{ "~fiber unwound ~main " });
    CHECK_EQUAL( 0, std::uncaught_exceptions() );
    CHECK( ! std::current_exception() );
}

// C24: a fiber is unwound by another thread than the one that constructed it: by the thread
// that resumed it first, or before it was resumed
void test_forced_unwind_thread() {
    std::string log;
    ctx::fiber_context f{ [&log]( ctx::fiber_context && caller) {
        unwound const t{ log, "t" };
        caller = std::move( caller).resume();
        return std::move( caller);
    }};
    int destroyed = 0;
    unwind_state state;
    ctx::fiber_context g{ counted_entry{ & destroyed, & log, & state } };
    std::thread{ [&f, &g] {
        f = std::move( f).resume();
        ctx::unwind( std::move( f) );
        ctx::unwind( std::move( g) );
    }}.join();
    CHECK( f.empty() );
    CHECK( g.empty() );
    CHECK_EQUAL( log, std::string{ "~t " });
    CHECK_EQUAL( 2, destroyed);
}

// What the handler of handler_frame() is for, beside int and my_exception: a class type,
// everything, i.e. catch ( ...), and nothing, i.e. there is no try block.
struct my_struct {};
struct everything {};
struct nothing {};

// what the body of the handler does
enum class body {
    empty,          // has no statements
    returns,        // return;
    rethrows,       // throw;
    throws,         // throws another exception
    resumes         // resumes another fiber
};

// suspends the fiber in a try block
template< typename E, body B >
[[gnu::noinline]] void handler_frame( ctx::fiber_context & caller, ctx::fiber_context & other, std::string & log) {
    unwound const h{ log, "h" };
    if constexpr ( std::is_same_v< E, nothing >) {
        swallow_inner( caller, log);
    } else if constexpr ( std::is_same_v< E, everything >) {
        try {
            swallow_inner( caller, log);
        } catch ( ...) {
            if constexpr ( body::returns == B) {
                log += "entered ";
                return;
            } else if constexpr ( body::rethrows == B) {
                log += "entered ";
                throw;
            } else if constexpr ( body::resumes == B) {
                log += "entered ";
                other = std::move( other).resume();
                log += "resumed ";
            } else {
                // body::throws terminates: U2 in test_fiber_context_terminate.cpp
                static_assert( body::empty == B);
            }
        }
    } else {
        try {
            swallow_inner( caller, log);
        } catch ( E &) {
            if constexpr ( body::returns == B) {
                log += "entered ";
                return;
            } else if constexpr ( body::rethrows == B) {
                log += "entered ";
                throw;
            } else if constexpr ( body::throws == B) {
                log += "entered ";
                throw my_exception{ "another exception" };
            } else if constexpr ( body::resumes == B) {
                log += "entered ";
                other = std::move( other).resume();
                log += "resumed ";
            }
        }
    }
    log += "behind ";
}

// unwinds a fiber that waits in handler_frame< E, B >() and returns what was executed
template< typename E, body B >
std::string unwind_handler_frame() {
    std::string log;
    ctx::fiber_context other{ [&log]( ctx::fiber_context && c) {
        log += "other ";
        return std::move( c);
    }};
    ctx::fiber_context f{ [&log, &other]( ctx::fiber_context && caller) {
        unwound const e{ log, "e" };
        handler_frame< E, B >( caller, other, log);
        log += "e ";
        return std::move( caller);
    }};
    f = std::move( f).resume();
    ctx::unwind( std::move( f) );
    CHECK( f.empty() );
    if ( ! other.empty() ) {
        // no handler resumed it
        ctx::unwind( std::move( other) );
    }
    return log;
}

// a handler for a type is not entered, whatever its body would do
template< typename E >
void check_typed_handler() {
    std::string const passed{ "~i ~h ~e " };
    CHECK_EQUAL( ( unwind_handler_frame< E, body::empty >() ), passed);
    CHECK_EQUAL( ( unwind_handler_frame< E, body::returns >() ), passed);
    CHECK_EQUAL( ( unwind_handler_frame< E, body::rethrows >() ), passed);
    CHECK_EQUAL( ( unwind_handler_frame< E, body::throws >() ), passed);
    CHECK_EQUAL( ( unwind_handler_frame< E, body::resumes >() ), passed);
}

// C25: the table in the documentation of unwind() (doc/fiber_context.qbk): a fiber waits in a
// try block and is unwound. A handler for a type is not entered. catch ( ...) is entered, and
// the unwinding continues behind it, also after the handler resumed another fiber: the code
// behind the handler is not executed.
void test_forced_unwind_handler_table() {
    CHECK_EQUAL( ( unwind_handler_frame< nothing, body::empty >() ), std::string{ "~i ~h ~e " });
    check_typed_handler< int >();
    check_typed_handler< my_struct >();
    check_typed_handler< my_exception >();
    CHECK_EQUAL( ( unwind_handler_frame< everything, body::empty >() ), std::string{ "~i ~h ~e " });
    CHECK_EQUAL( ( unwind_handler_frame< everything, body::returns >() ), std::string{ "~i entered ~h ~e " });
    CHECK_EQUAL( ( unwind_handler_frame< everything, body::rethrows >() ), std::string{ "~i entered ~h ~e " });
    CHECK_EQUAL( ( unwind_handler_frame< everything, body::resumes >() ),
                 std::string{ "~i entered other resumed ~h ~e " });
    CHECK_EQUAL( 0, std::uncaught_exceptions() );
    CHECK( ! std::current_exception() );
}

// C26: a handler that caught the unwinding resumes another fiber, which does not end but
// resumes the fiber that is unwound, out of a handler of its own. The two handlers do not
// disturb each other: `throw;` continues the unwinding, and the other fiber, which outlives
// it, still has its exception. The fiber that called unwind() can not be resumed by the
// handler: the fiber_context that represented it is empty.
void test_forced_unwind_resume_in_handler() {
    std::string log;
    ctx::fiber_context other{ [&log]( ctx::fiber_context && c) {
        try {
            throw my_exception{ "other " };
        } catch ( my_exception const& ex) {
            c = std::move( c).resume();
            log += ex.what();
        }
        return std::move( c);
    }};
    ctx::fiber_context f{ [&log, &other]( ctx::fiber_context && caller) {
        unwound const e{ log, "e" };
        try {
            swallow_inner( caller, log);
        } catch ( ...) {
            log += caller.empty() ? "entered " : "caller ";
            other = std::move( other).resume();
            log += other.empty() ? "ended " : "resumed ";
            throw;
        }
        log += "e ";
        return std::move( caller);
    }};
    f = std::move( f).resume();
    ctx::unwind( std::move( f) );
    CHECK( f.empty() );
    CHECK_EQUAL( log, std::string{ "~i entered resumed ~e " });
    CHECK( ! other.empty() );
    other = std::move( other).resume();
    CHECK( other.empty() );
    CHECK_EQUAL( log, std::string{ "~i entered resumed ~e other " });
    CHECK_EQUAL( 0, std::uncaught_exceptions() );
    CHECK( ! std::current_exception() );
}

// suspends the fiber in the handler that catches `thrown`
template< typename E, typename T >
[[gnu::noinline]] void waiting_handler( ctx::fiber_context & caller, std::string & log, T const& thrown) {
    unwound const h{ log, "h" };
    if constexpr ( std::is_same_v< E, everything >) {
        try {
            throw thrown;
        } catch ( ...) {
            swallow_inner( caller, log);
        }
    } else {
        try {
            throw thrown;
        } catch ( E &) {
            swallow_inner( caller, log);
        }
    }
    log += "behind ";
}

template< typename E, typename T >
std::string unwind_waiting_handler( T const& thrown) {
    std::string log;
    ctx::fiber_context f{ [&log, &thrown]( ctx::fiber_context && caller) {
        unwound const e{ log, "e" };
        try {
            waiting_handler< E >( caller, log, thrown);
        } catch ( ...) {
            log += "entered ";
        }
        log += "e ";
        return std::move( caller);
    }};
    f = std::move( f).resume();
    ctx::unwind( std::move( f) );
    CHECK( f.empty() );
    return log;
}

// C27: a fiber that waits in a handler is unwound from there: the handler ends, whatever it is
// for, and is not entered again. A catch ( ...) around it is entered, because the exception
// that the fiber handled is gone by then (inside of the handler it terminates the program: U3
// in test_fiber_context_terminate.cpp).
void test_forced_unwind_waiting_handler() {
    std::string const expected{ "~i ~h entered ~e " };
    CHECK_EQUAL( unwind_waiting_handler< int >( 1), expected);
    CHECK_EQUAL( unwind_waiting_handler< my_struct >( my_struct{}), expected);
    CHECK_EQUAL( unwind_waiting_handler< my_exception >( my_exception{ "abc" }), expected);
    CHECK_EQUAL( unwind_waiting_handler< everything >( 1), expected);
    CHECK_EQUAL( 0, std::uncaught_exceptions() );
    CHECK( ! std::current_exception() );
}
#endif

// sets a flag: a destructor that ends with a write
struct flag_setter {
    bool &  flag;

    ~flag_setter() {
        flag = true;
    }
};

// owns a fiber_context, like a generator
struct fiber_owner {
    ctx::fiber_context  f;

    [[gnu::noinline]] void release_and_throw() {
        ctx::fiber_context const released{ std::move( f) };
        throw my_exception{ "abc" };
    }
};

// left by an exception: ~flag_setter() runs, then ~fiber_context()
[[gnu::noinline]] void throw_with_owner( ctx::fiber_context && f, bool & flag) {
    fiber_owner owner{ std::move( f) };
    flag_setter const setter{ flag };
    try {
        owner.release_and_throw();
    } catch ( std::bad_alloc const&) {
        // not entered
    }
}

#if defined(BOOST_CONTEXT_FORCED_UNWIND)
// left by unwind(), in the same way
[[gnu::noinline]] void suspend_with_owner( ctx::fiber_context && f, ctx::fiber_context & caller,
                                           bool & flag, std::string & log) {
    fiber_owner const owner{ std::move( f) };
    flag_setter const setter{ flag };
    swallow_inner( caller, log);
}
#endif

// C28: what a destructor wrote is not lost if ~fiber_context() runs next while an exception or
// unwind() leaves the function: a function that owns a fiber_context, and the one of the
// library that calls the entry function. Without the barrier in ~fiber_context() GCC 15 and
// 16 lose it at -O2 and -O3 (not without optimization and at -Os).
void test_write_before_destructor() {
    {
        bool written = false;
        bool thrown = false;
        try {
            throw_with_owner( ctx::fiber_context{}, written);
        } catch ( my_exception const&) {
            thrown = true;
        }
        CHECK( thrown);
        CHECK( written);
    }
#if defined(BOOST_CONTEXT_FORCED_UNWIND)
    {
        bool written_by_function = false;
        bool written_by_entry = false;
        std::string log;
        ctx::fiber_context f{ [&]( ctx::fiber_context && caller) {
            flag_setter const setter{ written_by_entry };
            suspend_with_owner( ctx::fiber_context{}, caller, written_by_function, log);
            return std::move( caller);
        }};
        f = std::move( f).resume();
        ctx::unwind( std::move( f) );
        CHECK( f.empty() );
        CHECK_EQUAL( log, std::string{ "~i " });
        CHECK( written_by_function);
        CHECK( written_by_entry);
    }
#endif
}

// an entry function whose copy constructor throws
struct throwing_copy {
    throwing_copy() = default;

    throwing_copy( throwing_copy const&) {
        throw std::runtime_error{ "copy" };
    }

    ctx::fiber_context operator()( ctx::fiber_context && caller) {
        return std::move( caller);
    }
};

// a deleter that records calls and whether it was moved from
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

// C12: both constructors pass on an exception of the initialization of entry_copy; the
// stack constructor leaves the stack and the deleter to the caller
void test_throwing_copy() {
    throwing_copy fn;
    bool thrown = false;
    try {
        ctx::fiber_context f{ fn };
        f = std::move( f).resume();
    } catch ( std::runtime_error const&) {
        thrown = true;
    }
    CHECK( thrown);

    std::size_t const size = 64 * 1024;
    void * const mem = std::malloc( size);
    int calls = 0;
    flag_deleter d{ & calls };
    thrown = false;
    try {
        ctx::fiber_context f{ fn, std::span< std::byte >{ static_cast< std::byte * >( mem), size }, std::move( d) };
        f = std::move( f).resume();
    } catch ( std::runtime_error const&) {
        thrown = true;
    }
    CHECK( thrown);
    CHECK_EQUAL( 0, calls);
    CHECK( ! d.moved_from);
    std::free( mem);
}

// C13: a prepared fiber has no owning thread; the thread that resumes it first owns it
void test_can_resume() {
    bool parameter_can_resume = false;
    ctx::fiber_context f{ [&parameter_can_resume]( ctx::fiber_context && caller) {
        // the default fiber of the thread that resumed this fiber
        parameter_can_resume = caller.can_resume();
        caller = std::move( caller).resume();
        return std::move( caller);
    }};
    CHECK( f.can_resume() );
    bool prepared_other_thread = false;
    std::thread{ [&] { prepared_other_thread = f.can_resume(); } }.join();
    CHECK( prepared_other_thread);
    f = std::move( f).resume();
    CHECK( parameter_can_resume);
    CHECK( f.can_resume() );
    bool suspended_other_thread = true;
    std::thread{ [&] { suspended_other_thread = f.can_resume(); } }.join();
    CHECK( ! suspended_other_thread);
    f = std::move( f).resume();
    CHECK( f.empty() );

    // a prepared fiber is resumed first by a second thread, which owns it then
    ctx::fiber_context g{ []( ctx::fiber_context && caller) {
        caller = std::move( caller).resume();
        return std::move( caller);
    }};
    bool second_thread = false;
    bool first_thread = true;
    std::latch suspended{ 1 };
    std::latch checked{ 1 };
    std::thread t{ [&] {
        g = std::move( g).resume();
        second_thread = g.can_resume();
        suspended.count_down();
        checked.wait();
        g = std::move( g).resume();
    }};
    suspended.wait();
    first_thread = g.can_resume();
    checked.count_down();
    t.join();
    CHECK( second_thread);
    CHECK( ! first_thread);
    CHECK( g.empty() );
}

#if defined(BOOST_CONTEXT_MANAGE_EXCEPTION_STATE)
// C14: std::uncaught_exceptions() and the currently handled exception are those of the
// running fiber (P0876, appendices A - C)

std::string appendix_a;

struct Excp {
    char const * const  x;

    Excp( char const * x_) :
        x( x_) {
    }

    Excp( Excp const&) = default;

    ~Excp() {
        appendix_a += std::string{ "~" } + x + ";";
    }
};

// Appendix A: the exception object of a handler is destroyed when that handler exits
void test_appendix_a() {
    appendix_a.clear();
    ctx::fiber_context fiberB{ []( ctx::fiber_context && fiberA) {
        try {
            throw Excp( "lambda");
        } catch ( Excp const& exc) {
            fiberA = std::move( fiberA).resume();
            appendix_a += std::string{ "9:" } + exc.x + ";";
        }
        return std::move( fiberA);
    }};
    try {
        throw Excp( "main");
    } catch ( Excp const&) {
        fiberB = std::move( fiberB).resume();
        appendix_a += "6;";
    }
    fiberB = std::move( fiberB).resume();
    CHECK( fiberB.empty() );
    CHECK_EQUAL( appendix_a, std::string{ "6;~main;9:lambda;~lambda;" });
}

struct Bad : public std::runtime_error {
    Bad() :
        std::runtime_error( "Bad") {
    }
};

struct Worse : public std::runtime_error {
    Worse() :
        std::runtime_error( "Worse") {
    }
};

// Appendix B: throw; rethrows the exception that the running fiber handles
void test_appendix_b() {
    ctx::fiber_context fiberB{ []( ctx::fiber_context && fiberA) {
        try {
            throw Worse();
        } catch ( std::exception const&) {
            fiberA = std::move( fiberA).resume();
        }
        return std::move( fiberA);
    }};
    std::string caught_what;
    try {
        try {
            throw Bad();
        } catch ( std::exception const&) {
            fiberB = std::move( fiberB).resume();
            throw;
        }
    } catch ( std::exception const& caught) {
        caught_what = caught.what();
    }
    fiberB = std::move( fiberB).resume();
    CHECK( fiberB.empty() );
    CHECK_EQUAL( caught_what, std::string{ "Bad" });
}

// Appendix C: two fibers switch in destructors that run during unwinding and in catch blocks
ctx::fiber_context other_fiber;
std::vector< std::string > reports;

void yield() {
    std::move( other_fiber).resume_with( []( ctx::fiber_context && prev) {
        other_fiber = std::move( prev);
        return ctx::fiber_context{};
    });
}

// the count of uncaught exceptions and what() of the currently handled exception
void report( std::string const& name) {
    std::ostringstream os;
    os << name << ": " << std::uncaught_exceptions() << " ";
    if ( std::exception_ptr exc = std::current_exception() ) {
        try {
            std::rethrow_exception( exc);
        } catch ( std::exception const& err) {
            os << err.what();
        }
    } else {
        os << "nullptr";
    }
    reports.push_back( os.str() );
}

void check_reports( std::vector< std::string > const& expected) {
    CHECK_EQUAL( reports.size(), expected.size() );
    for ( std::size_t i = 0; i < reports.size() && i < expected.size(); ++i) {
        CHECK_EQUAL( reports[ i], expected[ i]);
    }
}

void hop( std::string const& name) {
    report( name + " before");
    yield();
    report( name + " after");
}

struct destruct {
    std::string     name;

    ~destruct() {
        hop( name + ": ~destruct()");
    }
};

void testcode( std::string const& name) {
    try {
        destruct d{ name };
        throw std::runtime_error{ name + " exception" };
    } catch ( std::exception const&) {
        hop( name + " catch block");
    }
}

ctx::fiber_context fiber_fn( ctx::fiber_context &&) {
    testcode( "fiber()");
    return std::move( other_fiber);
}

void test_appendix_c() {
    reports.clear();
    other_fiber = ctx::fiber_context{ fiber_fn };
    hop( "main()");
    testcode( "main()");
    CHECK( other_fiber.empty() );
    check_reports( {
        "main() before: 0 nullptr",
        "fiber(): ~destruct() before: 1 nullptr",
        "main() after: 0 nullptr",
        "main(): ~destruct() before: 1 nullptr",
        "fiber(): ~destruct() after: 1 nullptr",
        "fiber() catch block before: 0 fiber() exception",
        "main(): ~destruct() after: 1 nullptr",
        "main() catch block before: 0 main() exception",
        "fiber() catch block after: 0 fiber() exception",
        "main() catch block after: 0 main() exception" });
}

// C30: a fiber is prepared by one thread and resumed by another one, while both threads handle
// an exception. The fiber does not see these exceptions, throws and handles one itself, and
// each thread keeps its own.
void test_exception_state_thread() {
    reports.clear();
    ctx::fiber_context f;
    try {
        throw std::runtime_error{ "first" };
    } catch ( std::exception const&) {
        f = ctx::fiber_context{ []( ctx::fiber_context && caller) {
            report( "fiber, resumed first");
            try {
                throw std::runtime_error{ "fiber" };
            } catch ( std::exception const&) {
                caller = std::move( caller).resume();
                report( "fiber, resumed again");
            }
            return std::move( caller);
        }};
        std::thread{ [&f] {
            try {
                throw std::runtime_error{ "second" };
            } catch ( std::exception const&) {
                f = std::move( f).resume();
                report( "second thread, fiber suspended");
                f = std::move( f).resume();
                report( "second thread, fiber ended");
            }
        }}.join();
        report( "first thread");
    }
    CHECK( f.empty() );
    check_reports( {
        "fiber, resumed first: 0 nullptr",
        "second thread, fiber suspended: 0 second",
        "fiber, resumed again: 0 fiber",
        "second thread, fiber ended: 0 second",
        "first thread: 0 first" });
}
#endif

// C29: each fiber keeps its rounding mode, also if the fibers of a thread have different ones
// and every switch has to load the control register. The fibers are switched at every depth of
// a recursion. With BOOST_USE_SEGMENTED_STACKS the recursion leaves the first segment, so that
// a switch happens close to the end of a segment, too. A switch that calls
// __cxa_get_globals() can overflow the segment there: on i386 the function needs 920 bytes
// with glibc 2.44, where the access to its thread_local object saves the vector registers.
// Not with Clang on i386: compiled by Clang 23 with -O0 the deep recursion crashes.

#if ( ( defined(__x86_64__) || defined(__i386__) ) && ! defined(BOOST_USE_TSX) ) || defined(__s390x__) || \
    ( ( defined(__powerpc__) || defined(__ppc__) ) && ! defined(__powerpc64__) && ! defined(__ppc64__) && \
      ! defined(_SOFT_FLOAT) && ! defined(__NO_FPRS__) )
# define BOOST_CONTEXT_TEST_FP_CONTROL
# if defined(BOOST_USE_SEGMENTED_STACKS) && \
     ( defined(__x86_64__) || ( defined(__i386__) && ! defined(__clang__) ) )
static constexpr int fp_control_depth = 3000;
# else
static constexpr int fp_control_depth = 100;
# endif

static int fp_control_errors = 0;

template< int N >
[[gnu::noinline]] void fp_control_recursion( ctx::fiber_context & caller, int depth, int mode) {
    char volatile frame[ N];
    frame[ 0] = static_cast< char >( depth);
    frame[ N - 1] = static_cast< char >( depth);
    caller = std::move( caller).resume();
    fp_control_errors += mode != std::fegetround();
    if ( 0 < depth) {
        fp_control_recursion< N >( caller, depth - 1, mode);
    }
    caller = std::move( caller).resume();
    fp_control_errors += mode != std::fegetround();
    fp_control_errors += static_cast< char >( depth) != frame[ 0] || static_cast< char >( depth) != frame[ N - 1];
}

template< int N >
static void fp_control() {
    ctx::fiber_context up{ []( ctx::fiber_context && caller) {
            std::fesetround( FE_UPWARD);
            fp_control_recursion< N >( caller, fp_control_depth, FE_UPWARD);
            return std::move( caller);
        } };
    ctx::fiber_context down{ []( ctx::fiber_context && caller) {
            std::fesetround( FE_DOWNWARD);
            fp_control_recursion< N + 8 >( caller, fp_control_depth, FE_DOWNWARD);
            return std::move( caller);
        } };
    int switches = 0;
    while ( up) {
        up = std::move( up).resume();
        fp_control_errors += FE_TONEAREST != std::fegetround();
        down = std::move( down).resume();
        fp_control_errors += FE_TONEAREST != std::fegetround();
        ++switches;
    }
    CHECK( ! down);
    CHECK_EQUAL( switches, 2 * ( fp_control_depth + 1) + 1);
}

static void test_fp_control() {
    fp_control< 8 >();
    fp_control< 24 >();
    fp_control< 40 >();
    fp_control< 56 >();
    fp_control< 104 >();
    CHECK_EQUAL( fp_control_errors, 0);
}
#endif

int main() {
    test_empty();
    test_move_swap();
    test_entry();
    test_successor();
    test_resume_with();
    test_resume_with_callables();
    test_initial_resume_with();
    test_resume_with_exception();
    test_unwind_suspended();
    test_reentrant_resume_with();
    test_stack_ctor();
    test_default_stack_length();
#if defined(__linux__)
    test_default_stack_release();
#endif
#if defined(BOOST_CONTEXT_FORCED_UNWIND)
    test_forced_unwind();
    test_forced_unwind_prepared();
    test_forced_unwind_swallow();
    test_forced_unwind_deep();
    test_forced_unwind_nested();
    test_forced_unwind_handler();
    test_forced_unwind_thread();
    test_forced_unwind_handler_table();
    test_forced_unwind_resume_in_handler();
    test_forced_unwind_waiting_handler();
#endif
    test_write_before_destructor();
    test_throwing_copy();
    test_can_resume();
#if defined(BOOST_CONTEXT_TEST_FP_CONTROL)
    test_fp_control();
#endif
#if defined(BOOST_CONTEXT_MANAGE_EXCEPTION_STATE)
    test_appendix_a();
    test_appendix_b();
    test_appendix_c();
    test_exception_state_thread();
#endif
    return test::report_errors();
}
