
//          Copyright Oliver Kowalke 2026.
// Distributed under the Boost Software License, Version 1.0.
//    (See accompanying file LICENSE_1_0.txt or copy at
//          http://www.boost.org/LICENSE_1_0.txt)

// Recursive Fibonacci solved by a generator, after the Towers of Hanoi generator of
// "Stackful Coroutine Made Fast" (Photon libOS,
// https://photonlibos.github.io/blog/stackful-coroutine-made-fast, Fig. 4, 5, 9 and 13): the
// recursion fib(n) = fib(n - 1) + fib(n - 2) yields the value of each of its F(n + 1) leaves
// (fib(1) == 1, fib(0) == 0), and its caller consumes them one at a time; they add up to
// fib(n). The time per value is printed for n = 2 to 30, also relative to the plain recursion
// that hands each value to a callback.
//
// Jamfile.v2 builds this file three times:
//   fibonacci_fcontext    stackful: boost::context::fiber, separately assembled jump_fcontext()
//   fibonacci_inline_asm  stackful: boost::context::fiber, inline-asm (BOOST_USE_INLINE_ASM)
//   fibonacci_coroutine   stackless: a C++20 coroutine per recursion level
//                         (FIBONACCI_CXX20_COROUTINE)

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <utility>

#if defined(FIBONACCI_CXX20_COROUTINE)
# include <coroutine>
# include <exception>
#else
# include <memory>
# include <boost/context/fiber.hpp>
#endif

// order-sensitive digest of the values; every implementation has to produce the same
struct digest {
    std::uint64_t   value{ 0 };
    std::uint64_t   count{ 0 };

    void add( unsigned v) noexcept {
        value = value * 0x100000001b3 + v;
        ++count;
    }

    bool operator==( digest const& other) const noexcept {
        return value == other.value && count == other.count;
    }
};

// number of leaves of the recursion for n: F(n + 1)
static std::uint64_t leaves( int n) noexcept {
    std::uint64_t a = 1, b = 1;
    for ( int i = 2; i <= n; ++i) {
        a = std::exchange( b, a + b);
    }
    return b;
}

// the reference: function recursion + callback
typedef void ( * callback_t)( digest &, unsigned);

static void consume( digest & d, unsigned v) noexcept {
    d.add( v);
}

// read at run time, so that the recursion calls the callback instead of inlining it
static callback_t volatile callback = consume;

static void fibonacci_recursion( int n, callback_t cb, digest & d) {
    if ( n < 2) {
        cb( d, static_cast< unsigned >( n) );
        return;
    }
    fibonacci_recursion( n - 1, cb, d);
    fibonacci_recursion( n - 2, cb, d);
}

static void solve_recursion( int n, digest & d) {
    fibonacci_recursion( n, callback, d);
}

#if defined(FIBONACCI_CXX20_COROUTINE)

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

// the recursion as generators: each level re-yields the values of the two levels below, so
// that the value of a leaf passes every generator between the leaf and the caller
static generator< unsigned > fibonacci_generator( int n) {
    if ( n < 2) {
        co_yield static_cast< unsigned >( n);
        co_return;
    }
    for ( unsigned v : fibonacci_generator( n - 1) ) {
        co_yield v;
    }
    for ( unsigned v : fibonacci_generator( n - 2) ) {
        co_yield v;
    }
}

static void solve_generator( int n, digest & d) {
    for ( unsigned v : fibonacci_generator( n) ) {
        d.add( v);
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
// for each run would dominate the time of small n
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

// the recursion on the stack of the fiber; every leaf switches to the caller
static void fibonacci_fiber( ctx::fiber & caller, int n, unsigned & value) {
    if ( n < 2) {
        value = static_cast< unsigned >( n);
        caller = std::move( caller).resume();
        return;
    }
    fibonacci_fiber( caller, n - 1, value);
    fibonacci_fiber( caller, n - 2, value);
}

static void solve_generator( int n, digest & d) {
    unsigned value = 0;
    ctx::fiber generator{ std::allocator_arg, reused_stack{},
                          [n,&value]( ctx::fiber && caller) {
                              fibonacci_fiber( caller, n, value);
                              return std::move( caller);
                          } };
    while ( ( generator = std::move( generator).resume() ) ) {
        d.add( value);
    }
}

#endif

// fastest of five runs; each run solves fib(n) often enough for about 4 million values
template< typename Solve >
static double ns_per_value( int n, Solve solve, digest & d) {
    std::uint64_t const values = leaves( n);
    std::uint64_t const repetitions =
        ( std::max)( std::uint64_t{ 1 }, ( std::uint64_t{ 1 } << 22) / values);
    double best = ( std::numeric_limits< double >::max)();
    for ( int run = 0; run < 5; ++run) {
        digest current;
        auto const start = std::chrono::steady_clock::now();
        for ( std::uint64_t i = 0; i < repetitions; ++i) {
            solve( n, current);
        }
        auto const stop = std::chrono::steady_clock::now();
        double const ns = std::chrono::duration< double, std::nano >( stop - start).count();
        best = ( std::min)( best, ns / static_cast< double >( repetitions * values) );
        d = current;
    }
    return best;
}

int main() {
    std::printf( "generator: %s\n\n", generator_name);
    std::printf( "%5s %8s %11s %11s %9s\n", "n", "values", "recursion", "generator", "relative");
    std::printf( "%5s %8s %11s %11s %9s\n", "", "", "[ns/value]", "[ns/value]", "");
    for ( int n = 2; n <= 30; ++n) {
        digest expected, produced;
        double const t_recursion = ns_per_value( n, solve_recursion, expected);
        double const t_generator = ns_per_value( n, solve_generator, produced);
        if ( ! ( expected == produced) ) {
            std::fprintf( stderr, "n = %d: the generator produced other values than the recursion\n", n);
            return EXIT_FAILURE;
        }
        std::printf( "%5d %8llu %11.2f %11.2f %9.2f\n", n,
                     static_cast< unsigned long long >( leaves( n) ),
                     t_recursion, t_generator, t_generator / t_recursion);
    }
    return EXIT_SUCCESS;
}
