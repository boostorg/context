
//          Copyright 2026.
// Distributed under the Boost Software License, Version 1.0.
//    (See accompanying file LICENSE_1_0.txt or copy at
//          http://www.boost.org/LICENSE_1_0.txt)

// Values that the compiler keeps in registers must survive a switch to another context and
// back although that context leaves every register trashed, and each context keeps its own
// floating-point control state (MXCSR, x87 control-word).
//
// With the assembled implementation the switch is a call and jump_fcontext() itself preserves
// the callee-saved registers. With BOOST_USE_INLINE_ASM it is an asm statement and the
// compiler is told which registers it destroys: a register missing from that list shows up
// here as a corrupted value.
//
// x86_64 only, a no-op elsewhere.

#include <boost/context/detail/fcontext.hpp>
#include <boost/core/lightweight_test.hpp>

#if defined(__x86_64__) && ( defined(__GNUC__) || defined(__clang__) ) && \
    ! defined(__ILP32__) && ! defined(_WIN32)

#include <cstddef>
#include <cstdint>
#include <cstdlib>

namespace ctx = boost::context::detail;

#define BOOST_CONTEXT_TEST_REGS(X) \
    X(0) X(1) X(2) X(3) X(4) X(5) X(6) X(7) X(8) X(9) X(10) X(11) X(12) X(13) X(14) X(15)

static volatile std::uint64_t isrc[ 16];
static volatile double dsrc[ 16];

// what another context could have left behind in any register but rsp and rbp; always
// inlined so that the garbage is in the registers at the switch also without optimization
static inline __attribute__(( always_inline )) void trash_registers() {
    __asm__ __volatile__(
        "movabsq $0xdeadbeefdeadbeef, %%rax\n\t"
        "movq %%rax, %%rbx\n\t"
        "movq %%rax, %%rcx\n\t"
        "movq %%rax, %%rdx\n\t"
        "movq %%rax, %%rsi\n\t"
        "movq %%rax, %%rdi\n\t"
        "movq %%rax, %%r8\n\t"
        "movq %%rax, %%r9\n\t"
        "movq %%rax, %%r10\n\t"
        "movq %%rax, %%r11\n\t"
        "movq %%rax, %%r12\n\t"
        "movq %%rax, %%r13\n\t"
        "movq %%rax, %%r14\n\t"
        "movq %%rax, %%r15\n\t"
        "movq %%rax, %%xmm0\n\t"
        "movq %%rax, %%xmm1\n\t"
        "movq %%rax, %%xmm2\n\t"
        "movq %%rax, %%xmm3\n\t"
        "movq %%rax, %%xmm4\n\t"
        "movq %%rax, %%xmm5\n\t"
        "movq %%rax, %%xmm6\n\t"
        "movq %%rax, %%xmm7\n\t"
        "movq %%rax, %%xmm8\n\t"
        "movq %%rax, %%xmm9\n\t"
        "movq %%rax, %%xmm10\n\t"
        "movq %%rax, %%xmm11\n\t"
        "movq %%rax, %%xmm12\n\t"
        "movq %%rax, %%xmm13\n\t"
        "movq %%rax, %%xmm14\n\t"
        "movq %%rax, %%xmm15"
        :
        :
        : "rax", "rbx", "rcx", "rdx", "rsi", "rdi", "r8", "r9", "r10", "r11", "r12", "r13",
          "r14", "r15", "xmm0", "xmm1", "xmm2", "xmm3", "xmm4", "xmm5", "xmm6", "xmm7",
          "xmm8", "xmm9", "xmm10", "xmm11", "xmm12", "xmm13", "xmm14", "xmm15", "memory", "cc");
}

#if ! defined(BOOST_USE_TSX)

// MXCSR bits 6-15: DAZ, exception masks, rounding control, FTZ; bits 0-5 are sticky flags
// that any floating-point instruction may set
static const std::uint32_t mxcsr_control = 0xffc0;
static const std::uint32_t main_mxcsr = 0x7f80;    // round toward zero
static const std::uint32_t other_mxcsr = 0xdf80;   // round up, flush to zero
static const std::uint16_t main_cw = 0x0f7f;       // round toward zero, extended precision
static const std::uint16_t other_cw = 0x077f;      // round down, extended precision

static std::uint32_t get_mxcsr() {
    std::uint32_t v;
    __asm__ __volatile__( "stmxcsr %0" : "=m"( v) );
    return v & mxcsr_control;
}

static void set_mxcsr( std::uint32_t v) {
    __asm__ __volatile__( "ldmxcsr %0" : : "m"( v) );
}

static std::uint16_t get_cw() {
    std::uint16_t v;
    __asm__ __volatile__( "fnstcw %0" : "=m"( v) );
    return v;
}

static void set_cw( std::uint16_t v) {
    __asm__ __volatile__( "fldcw %0" : : "m"( v) );
}

#endif

static void other( ctx::transfer_t t) {
    // context-function entry: (rsp + 8) % 16 == 0, so the frame address is 16 byte aligned
    BOOST_TEST_EQ( reinterpret_cast< std::uintptr_t >( __builtin_frame_address( 0) ) % 16, 0u);
#if ! defined(BOOST_USE_TSX)
    set_mxcsr( other_mxcsr);
    set_cw( other_cw);
#endif
    for (;;) {
#if ! defined(BOOST_USE_TSX)
        BOOST_TEST_EQ( get_mxcsr(), other_mxcsr & mxcsr_control);
        BOOST_TEST_EQ( get_cw(), other_cw);
#endif
        trash_registers();
        t = ctx::jump_fcontext( t.fctx, nullptr);
    }
}

static void test_registers() {
    const std::size_t size = 64 * 1024;
    char * stack = static_cast< char * >( std::malloc( size) );
    BOOST_TEST( stack != nullptr);

    for ( std::size_t i = 0; i < 16; ++i) {
        isrc[ i] = 0x0123456789abcdefULL * ( i + 1) + i;
        dsrc[ i] = 1.5 * static_cast< double >( i + 1) + 0.25;
    }
    ctx::fcontext_t c = ctx::make_fcontext( stack + size, size, other);

    // No calls between loading the values and their last use: they may sit in any register
    // that the switch is not known to destroy (all vector registers are caller-saved, a call
    // would force them to the stack). Each value is loaded once from volatile memory, so the
    // compiler can not recompute it behind the switch.
#define BOOST_CONTEXT_TEST_LOAD(n) std::uint64_t a ## n = isrc[ n]; double d ## n = dsrc[ n];
    BOOST_CONTEXT_TEST_REGS(BOOST_CONTEXT_TEST_LOAD)
#undef BOOST_CONTEXT_TEST_LOAD

#if ! defined(BOOST_USE_TSX)
    set_mxcsr( main_mxcsr);
    set_cw( main_cw);
#endif

    ctx::transfer_t t = ctx::jump_fcontext( c, nullptr);
    for ( int i = 0; i < 3; ++i) {
        t = ctx::jump_fcontext( t.fctx, nullptr);
    }

    // Bit n is set for a corrupted integer a<n>, bit n + 16 for a corrupted double d<n>.
    unsigned bad = 0;
#define BOOST_CONTEXT_TEST_CHECK(n) \
    bad |= static_cast< unsigned >( a ## n != isrc[ n]) << n; \
    bad |= static_cast< unsigned >( d ## n != dsrc[ n]) << ( n + 16);
    BOOST_CONTEXT_TEST_REGS(BOOST_CONTEXT_TEST_CHECK)
#undef BOOST_CONTEXT_TEST_CHECK
    BOOST_TEST_EQ( bad, 0u);

#if ! defined(BOOST_USE_TSX)
    BOOST_TEST_EQ( get_mxcsr(), main_mxcsr & mxcsr_control);
    BOOST_TEST_EQ( get_cw(), main_cw);
    // default environment for the rest of the process
    set_mxcsr( 0x1f80);
    set_cw( 0x037f);
#endif

    std::free( stack);
}

int main() {
    test_registers();
    return boost::report_errors();
}

#else

int main() { return 0; }

#endif
