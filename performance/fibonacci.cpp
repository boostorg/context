
//          Copyright Oliver Kowalke 2026.
// Distributed under the Boost Software License, Version 1.0.
//    (See accompanying file LICENSE_1_0.txt or copy at
//          http://www.boost.org/LICENSE_1_0.txt)

// Recursive Fibonacci solved by generators, after the Towers of Hanoi generator of
// "Stackful Coroutine Made Fast" (Photon libOS,
// https://photonlibos.github.io/blog/stackful-coroutine-made-fast, Fig. 4, 5, 9 and 13): the
// recursion fib(n) = fib(n - 1) + fib(n - 2) yields the value of each of its F(n + 1) leaves
// (fib(1) == 1, fib(0) == 0), and its caller consumes them one at a time; they add up to
// fib(n). The time per value is printed for n = 2 to 30 for a generator on a fiber_context and
// for one of C++20 coroutines, and the time of the coroutines relative to the fiber.
//
// Jamfile.v2 builds one program:
//   fibonacci    stackful: std::experimental::fiber_context, fcontext_t (GNU inline assembly)
//                compared with stackless C++20 coroutines

#include <algorithm>
#include <chrono>
#include <coroutine>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <limits>
#include <span>
#include <utility>

#include <experimental/fiber_context>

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

namespace ctx = std::experimental;

// every generator runs on the same stack, as if a pool handed it out: allocating a stack
// for each run would dominate the time of small n
alignas( 64) static std::byte stack_memory[ 64 * 1024];

// the recursion on the stack of the fiber; every leaf switches to the caller
static void fibonacci_fiber( ctx::fiber_context & caller, int n, unsigned & value) {
    if ( n < 2) {
        value = static_cast< unsigned >( n);
        caller = std::move( caller).resume();
        return;
    }
    fibonacci_fiber( caller, n - 1, value);
    fibonacci_fiber( caller, n - 2, value);
}

static void solve_fiber( int n, digest & d) {
    unsigned value = 0;
    ctx::fiber_context generator{ [n,&value]( ctx::fiber_context && caller) {
                                      fibonacci_fiber( caller, n, value);
                                      return std::move( caller);
                                  },
                                  std::span< std::byte >{ stack_memory },
                                  []( std::span< std::byte >) noexcept {} };
    while ( ( generator = std::move( generator).resume() ) ) {
        d.add( value);
    }
}

// a generator whose coroutine can yield another generator; the caller resumes the coroutine
// of that one directly, so that a value does not pass through the coroutines of the levels
// above it
class generator {
public:
    struct promise_type;
    using handle_t = std::coroutine_handle< promise_type >;

    // suspends a coroutine and resumes another one
    struct transfer {
        std::coroutine_handle<> target;

        bool await_ready() const noexcept {
            return false;
        }

        std::coroutine_handle<> await_suspend( std::coroutine_handle<>) const noexcept {
            return target;
        }

        void await_resume() const noexcept {
        }
    };

    struct promise_type {
        // the outermost generator: its promise holds the current value and the coroutine to
        // resume
        promise_type * outermost{ this };
        handle_t innermost{ handle_t::from_promise( * this) };
        unsigned value{ 0 };

        // the coroutine that has yielded this generator, if any
        handle_t parent{};

        generator get_return_object() noexcept {
            return generator{ innermost };
        }

        std::suspend_always initial_suspend() const noexcept {
            return {};
        }

        transfer final_suspend() noexcept {
            if ( ! parent) {
                return { std::noop_coroutine() };
            }
            return { outermost->innermost = parent };
        }

        std::suspend_always yield_value( unsigned v) noexcept {
            outermost->value = v;
            return {};
        }

        transfer yield_value( generator const& g) noexcept {
            promise_type & callee = g.handle_.promise();
            callee.outermost = outermost;
            callee.parent = handle_t::from_promise( * this);
            return { outermost->innermost = g.handle_ };
        }

        void return_void() const noexcept {
        }

        void unhandled_exception() const noexcept {
            std::terminate();
        }
    };

    explicit generator( handle_t h) noexcept :
        handle_{ h } {
    }

    generator( generator &&) = delete;
    generator( generator const&) = delete;
    generator & operator=( generator &&) = delete;
    generator & operator=( generator const&) = delete;

    ~generator() {
        handle_.destroy();
    }

    // returns false if there are no more values
    bool next() {
        handle_.promise().innermost.resume();
        return ! handle_.done();
    }

    unsigned value() const noexcept {
        return handle_.promise().value;
    }

private:
    handle_t   handle_;
};

// each call of the recursion is a coroutine
static generator fibonacci_coroutine( int n) {
    if ( n < 2) {
        co_yield static_cast< unsigned >( n);
        co_return;
    }
    co_yield fibonacci_coroutine( n - 1);
    co_yield fibonacci_coroutine( n - 2);
}

static void solve_coroutine( int n, digest & d) {
    generator g = fibonacci_coroutine( n);
    while ( g.next() ) {
        d.add( g.value());
    }
}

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
    std::printf( "%5s %8s %11s %11s %9s\n", "n", "values", "fiber", "coroutine", "relative");
    std::printf( "%5s %8s %11s %11s %9s\n", "", "", "[ns/value]", "[ns/value]", "");
    for ( int n = 2; n <= 30; ++n) {
        digest expected, produced;
        double const t_fiber = ns_per_value( n, solve_fiber, expected);
        double const t_coroutine = ns_per_value( n, solve_coroutine, produced);
        if ( ! ( expected == produced) ) {
            std::fprintf( stderr, "n = %d: the values are different\n", n);
            return EXIT_FAILURE;
        }
        std::printf( "%5d %8llu %11.2f %11.2f %9.2f\n", n,
                     static_cast< unsigned long long >( leaves( n) ),
                     t_fiber, t_coroutine, t_coroutine / t_fiber);
    }
    return EXIT_SUCCESS;
}
