
//          Copyright Oliver Kowalke 2026.
// Distributed under the Boost Software License, Version 1.0.
//    (See accompanying file LICENSE_1_0.txt or copy at
//          http://www.boost.org/LICENSE_1_0.txt)

// Focused tests for contracts that are specific to context-impl=inline-asm:
// - suspend-site x resume-site matrix across jump_fcontext and ontop_fcontext
// - exceptions thrown by a raw ontop_fcontext callback are caught at the target's
//   suspension point
// - stack alignment at fresh context entry, after resuming the asm statement and
//   inside an ontop_fcontext callback
// General fcontext, fiber and call/cc behavior is covered by test_fcontext,
// test_fiber and test_callcc.
//
// The test is built only when the inline assembly implementation is supported; the
// preprocessor checks below mirror the supported compiler and architecture matrix.

#if ! defined(BOOST_USE_INLINE_ASM)
# error "test_inline_asm.cpp requires BOOST_USE_INLINE_ASM (context-impl=inline-asm)"
#endif

#if ! ( defined(__GNUC__) || defined(__clang__) )
# error "inline assembly context switch requires GCC or Clang"
#endif

#if defined(__clang__)
# if __clang_major__ < 12
#  error "inline assembly context switch requires Clang >= 12"
# endif
#elif defined(__GNUC__)
# if __GNUC__ < 10
#  error "inline assembly context switch requires GCC >= 10"
# endif
#endif

#if defined(__alpha__) && defined(__clang__)
# error "inline assembly context switch on alpha requires GCC"
#endif

#if defined(__loongarch64)
# if defined(__clang__)
#  if __clang_major__ < 17
#   error "inline assembly context switch on loongarch64 requires Clang >= 17"
#  endif
# elif defined(__GNUC__)
#  if __GNUC__ < 12
#   error "inline assembly context switch on loongarch64 requires GCC >= 12"
#  endif
# endif
#endif

#if defined(__sparc__) && defined(__arch64__) && defined(__clang__)
# if __clang_major__ < 15
#  error "inline assembly context switch on sparc64 requires Clang >= 15"
# endif
#endif

#if defined(__ELF__)
# if ! ( defined(__x86_64__) || defined(__i386__) || \
        defined(__powerpc64__) || defined(__powerpc__) || \
        ( defined(__riscv) && ( __riscv_xlen == 64) ) || defined(__s390x__) || \
        ( defined(__sparc__) && defined(__arch64__) ) || defined(__alpha__) || \
        defined(__loongarch64) || defined(__mips__) || \
        ( defined(__aarch64__) && ! defined(__ILP32__) ) || defined(__arm__) )
#  error "inline assembly context switch requires a supported ELF architecture"
# endif
# if defined(__arm__)
#  if ! defined(__ARM_ARCH) || __ARM_ARCH < 5
#   error "inline assembly context switch on arm requires ARMv5 or later"
#  endif
#  if defined(__thumb__) && ! defined(__thumb2__)
#   error "inline assembly context switch on arm does not support Thumb-1"
#  endif
#  if ! ( defined(__VFP_FP__) || defined(__SOFTFP__) )
#   error "inline assembly context switch on arm requires a supported floating-point ABI"
#  endif
# endif
# if defined(__mips__)
#  if ! ( ( defined(_ABIO32) && ( _MIPS_SIM == _ABIO32) ) || ( defined(_ABI64) && ( _MIPS_SIM == _ABI64) ) )
#   error "inline assembly context switch on mips requires the o32 or n64 ABI"
#  endif
#  if defined(__mips16) || defined(__mips_micromips)
#   error "inline assembly context switch on mips does not support MIPS16 or microMIPS"
#  endif
# endif
#elif defined(__APPLE__) && defined(__MACH__) && defined(__aarch64__) && ! defined(__ILP32__)
# if ! defined(__clang__)
#  error "inline assembly context switch on Apple arm64 requires Clang"
# endif
#elif defined(__APPLE__) && defined(__MACH__) && defined(__x86_64__) && ! defined(__ILP32__)
#elif defined(__APPLE__) && defined(__MACH__) && ( defined(__ppc__) || defined(__ppc64__) )
# if defined(__clang__)
#  error "inline assembly context switch on Apple PowerPC requires GCC"
# endif
#elif defined(_AIX)
#elif ( defined(_WIN32) || defined(__CYGWIN__) ) && defined(__x86_64__) && ! defined(__ILP32__)
#elif defined(_WIN32) && defined(__aarch64__) && ! defined(__ILP32__)
# if ! defined(__clang__)
#  error "inline assembly context switch on Windows arm64 requires Clang"
# endif
#elif defined(_WIN32) && defined(__i386__)
#else
# error "inline assembly context switch requires ELF, Apple arm64/x86_64/ppc/ppc64, AIX or Windows arm64/x86_64/i386"
#endif

#if defined(__ELF__) && defined(__CET__) && ( __CET__ & 2)
# error "inline assembly context switch does not support CET shadow stack"
#endif

#if defined(__riscv_shadow_stack)
# error "inline assembly context switch does not support the Zicfiss shadow stack"
#endif

#include <cstddef>
#include <cstdint>

#include <boost/context/detail/fcontext.hpp>
#include <boost/core/lightweight_test.hpp>

namespace ctx = boost::context::detail;

namespace {

#if defined(__arm__) || ( defined(__mips__) && defined(_ABIO32) && ( _MIPS_SIM == _ABIO32) )
# define BOOST_CONTEXT_TEST_STACK_ALIGNMENT 8
#else
# define BOOST_CONTEXT_TEST_STACK_ALIGNMENT 16
#endif

int markers[16];

alignas( 16) char matrix_stack[ 64 * 1024];
alignas( 16) char throw_jump_stack[ 64 * 1024];
alignas( 16) char throw_ontop_stack[ 64 * 1024];
alignas( 16) char alignment_stack[ 64 * 1024];

bool on_stack( void const * p, char const * begin, std::size_t size) {
    std::uintptr_t const addr = reinterpret_cast< std::uintptr_t >( p);
    std::uintptr_t const lo = reinterpret_cast< std::uintptr_t >( begin);
    return addr >= lo && addr < lo + size;
}

int matrix_errors = 0;
int matrix_worker_callback_calls = 0;
int matrix_main_callback_calls = 0;

ctx::transfer_t matrix_worker_callback_1( ctx::transfer_t t) {
    ++matrix_worker_callback_calls;
    if ( t.data != &markers[2]) {
        ++matrix_errors;
    }
    if ( ! on_stack( &t, matrix_stack, sizeof( matrix_stack) ) ) {
        ++matrix_errors;
    }
    ctx::transfer_t result = { t.fctx, &markers[13] };
    return result;
}

ctx::transfer_t matrix_main_callback_1( ctx::transfer_t t) {
    ++matrix_main_callback_calls;
    if ( t.data != &markers[3]) {
        ++matrix_errors;
    }
    if ( on_stack( &t, matrix_stack, sizeof( matrix_stack) ) ) {
        ++matrix_errors;
    }
    ctx::transfer_t result = { t.fctx, &markers[4] };
    return result;
}

ctx::transfer_t matrix_main_callback_2( ctx::transfer_t t) {
    ++matrix_main_callback_calls;
    if ( t.data != &markers[6]) {
        ++matrix_errors;
    }
    if ( on_stack( &t, matrix_stack, sizeof( matrix_stack) ) ) {
        ++matrix_errors;
    }
    ctx::transfer_t result = { t.fctx, &markers[7] };
    return result;
}

ctx::transfer_t matrix_worker_callback_2( ctx::transfer_t t) {
    ++matrix_worker_callback_calls;
    if ( t.data != &markers[8]) {
        ++matrix_errors;
    }
    if ( ! on_stack( &t, matrix_stack, sizeof( matrix_stack) ) ) {
        ++matrix_errors;
    }
    ctx::transfer_t result = { t.fctx, &markers[9] };
    return result;
}

// Every jump/ontop suspend-site is resumed from every jump/ontop resume-site:
//   1. worker suspended in jump_fcontext,  resumed by main's ontop_fcontext
//   2. worker suspended in ontop_fcontext, resumed by main's jump_fcontext
//   3. worker suspended in ontop_fcontext, resumed by main's ontop_fcontext
//   4. worker suspended in jump_fcontext,  resumed by main's jump_fcontext
// The symmetric main suspension points are also resumed from both sites.
void matrix_worker( ctx::transfer_t t) {
    if ( t.data != &markers[0]) {
        ++matrix_errors;
    }
    ctx::transfer_t u = ctx::jump_fcontext( t.fctx, &markers[1]);
    if ( u.data != &markers[13]) {
        ++matrix_errors;
    }
    u = ctx::ontop_fcontext( u.fctx, &markers[3], matrix_main_callback_1);
    if ( u.data != &markers[5]) {
        ++matrix_errors;
    }
    u = ctx::ontop_fcontext( u.fctx, &markers[6], matrix_main_callback_2);
    if ( u.data != &markers[9]) {
        ++matrix_errors;
    }
    u = ctx::jump_fcontext( u.fctx, &markers[10]);
    if ( u.data != &markers[11]) {
        ++matrix_errors;
    }
    ctx::jump_fcontext( u.fctx, &markers[12]);
    for (;;) {
        ctx::jump_fcontext( u.fctx, nullptr);
    }
}

void test_suspend_resume_matrix() {
    matrix_errors = 0;
    matrix_worker_callback_calls = 0;
    matrix_main_callback_calls = 0;

    ctx::fcontext_t context = ctx::make_fcontext(
        matrix_stack + sizeof( matrix_stack), sizeof( matrix_stack), matrix_worker);
    BOOST_TEST( nullptr != context);

    ctx::transfer_t t = ctx::jump_fcontext( context, &markers[0]);
    BOOST_TEST( t.data == &markers[1]);

    t = ctx::ontop_fcontext( t.fctx, &markers[2], matrix_worker_callback_1);
    BOOST_TEST( t.data == &markers[4]);

    t = ctx::jump_fcontext( t.fctx, &markers[5]);
    BOOST_TEST( t.data == &markers[7]);

    t = ctx::ontop_fcontext( t.fctx, &markers[8], matrix_worker_callback_2);
    BOOST_TEST( t.data == &markers[10]);

    t = ctx::jump_fcontext( t.fctx, &markers[11]);
    BOOST_TEST( t.data == &markers[12]);

    BOOST_TEST_EQ( matrix_errors, 0);
    BOOST_TEST_EQ( matrix_worker_callback_calls, 2);
    BOOST_TEST_EQ( matrix_main_callback_calls, 2);
}

struct inline_asm_test_exception {
};

ctx::fcontext_t throw_main_ctx = nullptr;
void * throw_expected_data = nullptr;
int throw_fn_calls = 0;
int throw_fn_bad_data = 0;
int throw_jump_caught = 0;
int throw_ontop_caught = 0;
int throw_normal_callback_calls = 0;
int throw_normal_callback_bad_data = 0;

ctx::transfer_t throwing_callback( ctx::transfer_t t) {
    ++throw_fn_calls;
    if ( t.data != throw_expected_data) {
        ++throw_fn_bad_data;
    }
    throw_main_ctx = t.fctx;
    throw inline_asm_test_exception();
}

ctx::transfer_t normal_main_callback( ctx::transfer_t t) {
    ++throw_normal_callback_calls;
    if ( t.data != &markers[4]) {
        ++throw_normal_callback_bad_data;
    }
    ctx::transfer_t result = { t.fctx, &markers[5] };
    return result;
}

void throw_jump_worker( ctx::transfer_t t) {
    try {
        ctx::jump_fcontext( t.fctx, &markers[0]);
    } catch ( inline_asm_test_exception const&) {
        ++throw_jump_caught;
    }
    ctx::jump_fcontext( throw_main_ctx, &markers[1]);
    for (;;) {
        ctx::jump_fcontext( throw_main_ctx, nullptr);
    }
}

void throw_ontop_worker( ctx::transfer_t t) {
    try {
        ctx::ontop_fcontext( t.fctx, &markers[4], normal_main_callback);
    } catch ( inline_asm_test_exception const&) {
        ++throw_ontop_caught;
    }
    ctx::jump_fcontext( throw_main_ctx, &markers[6]);
    for (;;) {
        ctx::jump_fcontext( throw_main_ctx, nullptr);
    }
}

// A callback passed to raw ontop_fcontext() runs on the target stack after the switch
// asm has resumed. An exception it throws unwinds into the target's catch block around
// the suspend call, and the callback's transfer_t carries the target's fctx so the
// target can resume the resumer after catching.
void test_throwing_ontop_callback() {
    {
        ctx::fcontext_t context = ctx::make_fcontext(
            throw_jump_stack + sizeof( throw_jump_stack), sizeof( throw_jump_stack),
            throw_jump_worker);
        BOOST_TEST( nullptr != context);

        throw_expected_data = &markers[2];
        ctx::transfer_t t = ctx::jump_fcontext( context, &markers[3]);
        BOOST_TEST( t.data == &markers[0]);

        t = ctx::ontop_fcontext( t.fctx, &markers[2], throwing_callback);
        BOOST_TEST( t.data == &markers[1]);
        BOOST_TEST_EQ( throw_jump_caught, 1);
    }
    {
        ctx::fcontext_t context = ctx::make_fcontext(
            throw_ontop_stack + sizeof( throw_ontop_stack), sizeof( throw_ontop_stack),
            throw_ontop_worker);
        BOOST_TEST( nullptr != context);

        throw_expected_data = &markers[8];
        ctx::transfer_t t = ctx::jump_fcontext( context, &markers[7]);
        BOOST_TEST( t.data == &markers[5]);

        t = ctx::ontop_fcontext( t.fctx, &markers[8], throwing_callback);
        BOOST_TEST( t.data == &markers[6]);
        BOOST_TEST_EQ( throw_ontop_caught, 1);
    }
    BOOST_TEST_EQ( throw_fn_calls, 2);
    BOOST_TEST_EQ( throw_fn_bad_data, 0);
    BOOST_TEST_EQ( throw_normal_callback_calls, 1);
    BOOST_TEST_EQ( throw_normal_callback_bad_data, 0);
}

volatile std::uintptr_t alignment_sink = 0;
std::uintptr_t alignment_values[8];
int alignment_value_count = 0;
int alignment_errors = 0;

void record_stack_alignment() {
    alignas( BOOST_CONTEXT_TEST_STACK_ALIGNMENT) char local;
    std::uintptr_t const addr = reinterpret_cast< std::uintptr_t >( &local);
    alignment_sink = addr;
    alignment_values[ alignment_value_count] = alignment_sink;
    ++alignment_value_count;
}

ctx::transfer_t alignment_callback( ctx::transfer_t t) {
    record_stack_alignment();
    if ( t.data != &markers[3]) {
        ++alignment_errors;
    }
    if ( ! on_stack( &t, alignment_stack, sizeof( alignment_stack) ) ) {
        ++alignment_errors;
    }
    ctx::transfer_t result = { t.fctx, &markers[4] };
    return result;
}

void alignment_worker( ctx::transfer_t t) {
    record_stack_alignment();
    ctx::transfer_t u = ctx::jump_fcontext( t.fctx, &markers[0]);
    if ( u.data != &markers[1]) {
        ++alignment_errors;
    }
    record_stack_alignment();
    u = ctx::jump_fcontext( u.fctx, &markers[2]);
    if ( u.data != &markers[4]) {
        ++alignment_errors;
    }
    record_stack_alignment();
    ctx::jump_fcontext( u.fctx, &markers[5]);
    for (;;) {
        ctx::jump_fcontext( u.fctx, nullptr);
    }
}

void test_stack_alignment() {
    alignment_value_count = 0;
    alignment_errors = 0;

    ctx::fcontext_t context = ctx::make_fcontext(
        alignment_stack + sizeof( alignment_stack), sizeof( alignment_stack),
        alignment_worker);
    BOOST_TEST( nullptr != context);

    ctx::transfer_t t = ctx::jump_fcontext( context, &markers[0]);
    BOOST_TEST( t.data == &markers[0]);

    t = ctx::jump_fcontext( t.fctx, &markers[1]);
    BOOST_TEST( t.data == &markers[2]);

    t = ctx::ontop_fcontext( t.fctx, &markers[3], alignment_callback);
    BOOST_TEST( t.data == &markers[5]);

    BOOST_TEST_EQ( alignment_errors, 0);
    BOOST_TEST_EQ( alignment_value_count, 4);
    for ( int i = 0; i < alignment_value_count; ++i) {
        BOOST_TEST( ( alignment_values[i] % BOOST_CONTEXT_TEST_STACK_ALIGNMENT) == 0);
    }
}

#if defined(__mips__) || defined(__alpha__)

alignas( 16) char gp_stack[ 64 * 1024];

// the global pointer ($28 on mips, $29 on alpha) at this point of the caller; a call
// would let the callee recompute it
inline __attribute__(( always_inline )) std::uintptr_t read_gp() {
    std::uintptr_t gp;
#if defined(__mips__)
    __asm__ __volatile__( "move  %0, $28" : "=r"( gp) );
#else
    __asm__ __volatile__( "bis   $31, $29, %0" : "=r"( gp) );
#endif
    return gp;
}

// Leaves a foreign value in the global pointer at every switch, as code of another shared
// object does. It is written behind the compiler's back on purpose; nothing in this loop
// reads it.
void gp_worker( ctx::transfer_t t) {
    for (;;) {
#if defined(__mips__)
        __asm__ __volatile__( "li    $28, 1" : : : "memory");
#else
        __asm__ __volatile__( "lda   $29, 1($31)" : : : "memory");
#endif
        t = ctx::jump_fcontext( t.fctx, nullptr);
    }
}

// The switch hands every resumed context the global pointer it had when it suspended.
// Clang's o32 lowering also uses $28 as a scratch register in optimized code, so keep
// this function unoptimized to stop the compiler from reusing $28 between the two reads.
#if defined(__clang__)
__attribute__(( optnone ))
#endif
void test_global_pointer() {
    ctx::fcontext_t context = ctx::make_fcontext(
        gp_stack + sizeof( gp_stack), sizeof( gp_stack), gp_worker);
    BOOST_TEST( nullptr != context);
    std::uintptr_t const before = read_gp();
    ctx::transfer_t t = ctx::jump_fcontext( context, nullptr);
    for ( int i = 0; i < 3; ++i) {
        t = ctx::jump_fcontext( t.fctx, nullptr);
    }
    std::uintptr_t const after = read_gp();
    BOOST_TEST_EQ( before, after);
}

#endif

#undef BOOST_CONTEXT_TEST_STACK_ALIGNMENT

}

int main() {
    test_suspend_resume_matrix();
    test_throwing_ontop_callback();
    test_stack_alignment();
#if defined(__mips__) || defined(__alpha__)
    test_global_pointer();
#endif
    return boost::report_errors();
}
