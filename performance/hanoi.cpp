
//          Copyright Oliver Kowalke 2026.
// Distributed under the Boost Software License, Version 1.0.
//    (See accompanying file LICENSE_1_0.txt or copy at
//          http://www.boost.org/LICENSE_1_0.txt)

// Towers of Hanoi solved by a generator, after "Stackful Coroutine Made Fast" (Photon libOS,
// https://photonlibos.github.io/blog/stackful-coroutine-made-fast, Fig. 4, 5, 9 and 13): a
// recursion n levels deep produces the 2^n - 1 moves of n disks, and its caller consumes them
// one at a time. The time per move is printed for 2 to 20 disks, also relative to the plain
// recursion that hands each move to a callback.
//
// Jamfile.v2 builds this file three times:
//   hanoi_fcontext    stackful: boost::context::fiber, separately assembled jump_fcontext()
//   hanoi_inline_asm  stackful: boost::context::fiber, inline-asm (BOOST_USE_INLINE_ASM)
//   hanoi_coroutine   stackless: a C++20 coroutine per recursion level (HANOI_CXX20_COROUTINE)

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <utility>

#if defined(HANOI_CXX20_COROUTINE)
# include <coroutine>
# include <exception>
#else
# include <memory>
# include <boost/context/fiber.hpp>
#endif

// a move: disk n from rod f to rod t
inline unsigned encode( int n, char f, char t) noexcept {
    return static_cast< unsigned >( n) + ( static_cast< unsigned >( f) << 8) +
           ( static_cast< unsigned >( t) << 16);
}

// order-sensitive digest of the moves; every implementation has to produce the same
struct digest {
    std::uint64_t   value{ 0 };
    std::uint64_t   count{ 0 };

    void add( unsigned move) noexcept {
        value = value * 0x100000001b3 + move;
        ++count;
    }

    bool operator==( digest const& other) const noexcept {
        return value == other.value && count == other.count;
    }
};

// the reference: function recursion + callback (Fig. 4)
typedef void ( * callback_t)( digest &, unsigned);

static void consume( digest & d, unsigned move) noexcept {
    d.add( move);
}

// read at run time, so that the recursion calls the callback instead of inlining it
static callback_t volatile callback = consume;

static void hanoi_recursion( int n, char f, char t, char a, callback_t cb, digest & d) {
    if ( 0 == n) {
        return;
    }
    hanoi_recursion( n - 1, f, a, t, cb, d);
    cb( d, encode( n, f, t) );
    hanoi_recursion( n - 1, a, t, f, cb, d);
}

static void solve_recursion( int n, digest & d) {
    hanoi_recursion( n, 'a', 'c', 'b', callback, d);
}

#if defined(HANOI_CXX20_COROUTINE)

static char const * const generator_name = "C++20 coroutine (stackless)";

// minimal generator: co_yield suspends the coroutine and returns to the one that resumed it
template< typename T >
class generator {
public:
    struct promise_type {
        T   value{};

        generator get_return_object() noexcept {
            return generator{ std::coroutine_handle< promise_type >::from_promise( * this) };
        }

        std::suspend_always initial_suspend() const noexcept {
            return {};
        }

        std::suspend_always final_suspend() const noexcept {
            return {};
        }

        std::suspend_always yield_value( T v) noexcept {
            value = v;
            return {};
        }

        void return_void() const noexcept {
        }

        void unhandled_exception() const noexcept {
            std::terminate();
        }
    };

    struct sentinel {
    };

    class iterator {
    private:
        std::coroutine_handle< promise_type >   h_;

    public:
        explicit iterator( std::coroutine_handle< promise_type > h) noexcept :
            h_{ h } {
        }

        iterator & operator++() {
            h_.resume();
            return * this;
        }

        T operator*() const noexcept {
            return h_.promise().value;
        }

        bool operator==( sentinel) const noexcept {
            return h_.done();
        }
    };

    explicit generator( std::coroutine_handle< promise_type > h) noexcept :
        h_{ h } {
    }

    generator( generator && other) noexcept :
        h_{ std::exchange( other.h_, nullptr) } {
    }

    generator( generator const&) = delete;
    generator & operator=( generator const&) = delete;
    generator & operator=( generator &&) = delete;

    ~generator() {
        if ( h_) {
            h_.destroy();
        }
    }

    iterator begin() {
        h_.resume();
        return iterator{ h_ };
    }

    sentinel end() const noexcept {
        return {};
    }

private:
    std::coroutine_handle< promise_type >   h_;
};

// the recursion as generators: each level re-yields the moves of the level below, so that a
// move of the smallest disk passes all n generators on its way to the caller
static generator< unsigned > hanoi_generator( int n, char f, char t, char a) {
    if ( 0 == n) {
        co_return;
    }
    for ( unsigned move : hanoi_generator( n - 1, f, a, t) ) {
        co_yield move;
    }
    co_yield encode( n, f, t);
    for ( unsigned move : hanoi_generator( n - 1, a, t, f) ) {
        co_yield move;
    }
}

static void solve_generator( int n, digest & d) {
    for ( unsigned move : hanoi_generator( n, 'a', 'c', 'b') ) {
        d.add( move);
    }
}

#else

namespace ctx = boost::context;

# if defined(BOOST_USE_INLINE_ASM)
static char const * const generator_name = "boost::context::fiber, inline-asm (stackful)";
# elif defined(BOOST_USE_UCONTEXT)
static char const * const generator_name = "boost::context::fiber, ucontext_t (stackful)";
# elif defined(BOOST_USE_WINFIB)
static char const * const generator_name = "boost::context::fiber, Windows fiber (stackful)";
# else
static char const * const generator_name = "boost::context::fiber, fcontext_t (stackful)";
# endif

// every generator runs on the same stack, as if a pool handed it out: allocating a stack
// for each tower would dominate the time of small towers
alignas( 64) static char stack_memory[ 64 * 1024];

class reused_stack {
public:
    ctx::stack_context allocate() noexcept {
        ctx::stack_context sctx;
        sctx.size = sizeof( stack_memory);
        sctx.sp = stack_memory + sizeof( stack_memory);
        return sctx;
    }

    void deallocate( ctx::stack_context &) noexcept {
    }
};

// the recursion of Fig. 9 (b) on the stack of the fiber; every move switches to the caller
static void hanoi_fiber( ctx::fiber & caller, int n, char f, char t, char a, unsigned & move) {
    if ( 0 == n) {
        return;
    }
    hanoi_fiber( caller, n - 1, f, a, t, move);
    move = encode( n, f, t);
    caller = std::move( caller).resume();
    hanoi_fiber( caller, n - 1, a, t, f, move);
}

static void solve_generator( int n, digest & d) {
    unsigned move = 0;
    ctx::fiber generator{ std::allocator_arg, reused_stack{},
                          [n,&move]( ctx::fiber && caller) {
                              hanoi_fiber( caller, n, 'a', 'c', 'b', move);
                              return std::move( caller);
                          } };
    while ( ( generator = std::move( generator).resume() ) ) {
        d.add( move);
    }
}

#endif

// fastest of five runs; each run solves the tower often enough for about 4 million moves
template< typename Solve >
static double ns_per_move( int n, Solve solve, digest & d) {
    std::uint64_t const moves = ( std::uint64_t{ 1 } << n) - 1;
    std::uint64_t const repetitions =
        ( std::max)( std::uint64_t{ 1 }, ( std::uint64_t{ 1 } << 22) / moves);
    double best = ( std::numeric_limits< double >::max)();
    for ( int run = 0; run < 5; ++run) {
        digest current;
        auto const start = std::chrono::steady_clock::now();
        for ( std::uint64_t i = 0; i < repetitions; ++i) {
            solve( n, current);
        }
        auto const stop = std::chrono::steady_clock::now();
        double const ns = std::chrono::duration< double, std::nano >( stop - start).count();
        best = ( std::min)( best, ns / static_cast< double >( repetitions * moves) );
        d = current;
    }
    return best;
}

int main() {
    std::printf( "generator: %s\n\n", generator_name);
    std::printf( "%5s %8s %11s %11s %9s\n", "disks", "moves", "recursion", "generator", "relative");
    std::printf( "%5s %8s %11s %11s %9s\n", "", "", "[ns/move]", "[ns/move]", "");
    for ( int n = 2; n <= 20; ++n) {
        digest expected, produced;
        double const t_recursion = ns_per_move( n, solve_recursion, expected);
        double const t_generator = ns_per_move( n, solve_generator, produced);
        if ( ! ( expected == produced) ) {
            std::fprintf( stderr, "%d disks: the generator produced other moves than the recursion\n", n);
            return EXIT_FAILURE;
        }
        std::printf( "%5d %8llu %11.2f %11.2f %9.2f\n", n,
                     static_cast< unsigned long long >( ( std::uint64_t{ 1 } << n) - 1),
                     t_recursion, t_generator, t_generator / t_recursion);
    }
    return EXIT_SUCCESS;
}
